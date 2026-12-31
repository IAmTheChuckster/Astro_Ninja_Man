/* Changes to the game itself, made to the RAM copy of the .nes file.
 *
 * Ground in layers. The game draws the ground of stages 1 and 4 (and 6) as three
 * strips at 1/2, 1 and 2 pixels per frame, but moves that of stages 2, 3 and 5
 * (Quick) as one piece. Here all stages use the strips, and 2 and 5 get a fourth
 * at 3 pixels for the clouds at the bottom. The screen is split by scanline
 * interrupts; the stage number is in $0321. */
#include "nes.h"

#define FIXED (16 + 63 * 0x2000 - 0xE000)       /* CPU $E000-$FFFF in the file */
#define TILE  (16 + NES_PRG_SIZE)

static void put(uint8_t *at, const uint8_t *from, int n) { while (n--) *at++ = *from++; }

/* Give one pixel row (0-7) of a run of tiles one colour. */
static void row(uint8_t *nes, int tile, int count, int y, int colour)
{
    uint8_t *p = nes + TILE + tile * 16 + y;
    for (; count; count--, p += 16) {
        p[0] = colour & 1 ? 0xFF : 0;
        p[8] = colour & 2 ? 0xFF : 0;
    }
}

/* ---- Five stages in one game ----
 * The game numbers its stages 1 to 4 in $0321 and Quick Game's stage 5. That stage
 * is now played third, so the order is 1, 2, 5, 3, 4. Players see the position
 * (1 to 5) instead of that number, and the score table stores the position, with
 * 6 for a cleared game (it was 5). */
static const struct { uint8_t bank; uint16_t at; uint8_t n, code[27]; } patches[] = {
    /* tables, in unused space: */
    { 63, 0xF620, 7, { 0, 1, 2, 4, 5, 3, 6 } },         /* number to position */
    { 63, 0xF628, 7, { 1, 2, 5, 4, 0, 3, 1 } },         /* number to the next stage's */
    { 63, 0xF630, 7, { 1, 1, 2, 5, 3, 4, 1 } },         /* position to number */
    { 63, 0xF638, 7, { 1, 1, 2, 4, 5, 3, 1 } },         /* number to Option's position */
    /* F640: print the position */
    { 63, 0xF640, 9, { 0xAE, 0x21, 0x03, 0xBD, 0x20, 0xF6, 0x4C, 0x52, 0xF8 } },
    /* F650: Option's position to the number, then the two instructions replaced */
    { 63, 0xF650, 15, { 0xAE, 0x21, 0x03, 0xBD, 0x30, 0xF6, 0x8D, 0x21, 0x03,
                        0xA9, 0x00, 0x8D, 0x61, 0x03, 0x60 } },
    /* F660: after a real game, store the position for the score table; keeps A */
    { 63, 0xF660, 15, { 0xAC, 0x2E, 0x03, 0xD0, 0x09, 0xAE, 0x21, 0x03,
                        0xBC, 0x20, 0xF6, 0x8C, 0x21, 0x03, 0x60 } },

    /* F670: called by the main loop ($FF17) in place of $E000, which runs the current
     * game state. If OPTION_NOW is set: fade out and switch to Option. */
    { 63, 0xF670, 27, { 0xAD, 0x90, 0xF6, 0xD0, 0x03, 0x4C, 0x00, 0xE0,
                        0xA9, 0x00, 0x8D, 0x0A, 0x03, 0x8D, 0x05, 0x03,
                        0x20, 0x54, 0xFC, 0x20, 0x7B, 0xFC, 0xA9, 0x0E, 0x4C, 0x30, 0xFD } },
    { 63, 0xF690, 1, { 0 } },
    { 63, 0xFF17, 3, { 0x20, 0x70, 0xF6 } },

    /* stage clear: always "STAGE n CLEAR", then on to the next stage */
    { 57, 0xB913, 2, { 0xC9, 0xFF } },
    { 57, 0xB938, 6, { 0x20, 0x40, 0xF6, 0xEA, 0xEA, 0xEA } },
    { 57, 0xB9B9, 3, { 0x4C, 0xC5, 0xB9 } },
    { 57, 0xB9C5, 10, { 0xAA, 0xBD, 0x28, 0xF6, 0x8D, 0x21, 0x03, 0x4C, 0xC0, 0xB9 } },
    /* game over */
    { 58, 0xA51E, 9, { 0x20, 0x60, 0xF6, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA } },
    /* ending */
    { 60, 0xBC76, 3, { 0x20, 0x8D, 0xBC } },
    { 60, 0xBC8D, 6, { 0xA2, 0x06, 0x8E, 0x21, 0x03, 0x60 } },
    /* score entry and table: one table, and 6 means cleared */
    { 60, 0xB373, 3, { 0x4C, 0x76, 0xB3 } },
    { 60, 0xB071, 2, { 0xC9, 0x06 } },
    { 60, 0xA54C, 2, { 0xC9, 0x06 } },
    { 60, 0xA4AD, 3, { 0x4C, 0xDA, 0xA4 } },
    /* Option: stages 1 to 5, by position */
    { 58, 0xA9E3, 1, { 5 } },
    { 58, 0xAC55, 2, { 0xC9, 0xFF } },
    { 58, 0xAA1C, 14, { 0xAE, 0x21, 0x03, 0xBD, 0x38, 0xF6, 0x8D, 0x21, 0x03,
                        0xEA, 0xEA, 0xEA, 0xEA, 0xEA } },
    { 58, 0xABFC, 5, { 0x20, 0x50, 0xF6, 0xEA, 0xEA } },
};

static uint8_t *game;

static uint8_t *code_at(int bank, int at) { return game + 16 + bank * 0x2000 + (at & 0x1FFF); }

static void five_stages(void)
{
    int i;
    for (i = 0; i < (int)(sizeof patches / sizeof *patches); i++)
        put(code_at(patches[i].bank, patches[i].at), patches[i].code, patches[i].n);
    for (i = 0xA320; i < 0xA3A0; i++) *code_at(60, i) = 0; /* Quick Game's score table */
}

/* ---- Title and credits ----
 * The menu is part of the title picture, in tiles used nowhere else, so its text
 * is changed by redrawing those tiles. */
#define BOX_TILE (217 * 64 - 0x40)      /* the picture's tile number 0 */
#define FONT     (13 * 64 - 0x40)       /* capitals, in ASCII order */
#define OPTION_NOW 0xF690               /* set to open Option, bank 63 */
#define CURSOR   0xB893                 /* its height for each menu line, bank 59 */
enum { BLACK = 1, WHITE = 3 };

static const uint8_t box_row[4] = { 0x42, 0x60, 0x88, 0xA4 }; /* tiles at column 9, rows 22-25 */

static int box_tile(int col, int row)
{
    int t = box_row[row];
    if (row == 2) t += col;                                   /* 88 89 8A... */
    else if (row == 3) t = col == 0 ? 0xA4 : col >= 2 && col <= 8 ? 0xA3 + col : col == 13 ? 0xAC : 0x89;
    else t += col;
    return BOX_TILE + t;
}

/* x, y: screen position */
static void box_dot(int x, int y, int colour)
{
    uint8_t *p = game + TILE + box_tile(x / 8 - 9, y / 8 - 22) * 16 + (y & 7), m = 0x80 >> (x & 7);
    p[0] = (p[0] & ~m) | (colour & 1 ? m : 0);
    p[8] = (p[8] & ~m) | (colour & 2 ? m : 0);
}

static void box_text(int x, int y, const char *s)
{
    int i, j;
    for (; *s; s++, x += 8) {
        const uint8_t *g = game + TILE + (FONT + *s) * 16;
        if (*s == ' ') { x -= 4; continue; }
        for (j = 0; j < 8; j++) for (i = 0; i < 8; i++)
            if (g[j + 8] & (0x80 >> i)) box_dot(x + i, y + j, WHITE);
    }
}

static void title_text(int ready)
{
    int x, y;
    for (y = 180; y < 206; y++) for (x = 80; x < 176; x++) box_dot(x, y, BLACK);
    if (ready) {
        box_text(91, 187, "NORMAL GAME");
    } else {
        box_text(85, 182, "INSERT COIN");
        box_text(97, 192, "TO START");
    }
    *code_at(59, CURSOR) = ready ? 0xB9 : 0xF0;                   /* F0 = off the screen */
    *code_at(59, CURSOR + 1) = *code_at(59, CURSOR + 2) = 0xF0;
#ifdef NES_BLITTER
    vid_tiles_changed(BOX_TILE + 0x42, 0xAD - 0x42);
#endif
}

/* Game states in $B8, with the step in $B9 */
enum { ST_TITLE = 1, ST_PLAY = 2, ST_OPTION2 = 3, ST_SCORES = 7, ST_INTRO = 8,
       ST_SCORES2 = 11, ST_SCORES3 = 12, ST_OPTION = 14, MENU = 3 };

static struct { int credits, shown; uint8_t old, state, step, wake, leave, armed, tick; } arcade;

void game_input(uint8_t in)
{
    uint8_t state = nes_ram[0xB8], step = nes_ram[0xB9], now = in & ~arcade.old, out = in & ~NES_SELECT;
    int option = state == ST_OPTION || state == ST_OPTION2;
    int attract = state == ST_INTRO || state == ST_SCORES || state == ST_SCORES2 || state == ST_SCORES3
        || (state == ST_PLAY && nes_ram[0x77]);
    int test = (in & GAME_TEST) == GAME_TEST && (arcade.old & GAME_TEST) != GAME_TEST;

    if ((in & GAME_TEST) == GAME_TEST) out &= ~GAME_TEST;
    if ((now & NES_SELECT) && arcade.credits < 99) { arcade.credits++; arcade.wake = 1; }
    if (test) {                                               /* works anywhere */
        if (option) arcade.leave = 1;
        else *code_at(63, OPTION_NOW) = 1;
    }
    if (!option) arcade.leave = 0;
    if (option && *code_at(63, OPTION_NOW)) {                 /* arrived */
        *code_at(63, OPTION_NOW) = 0;
        if (!nes_ram[0x32E]) nes_ram[0x321] = 1;
    }
    if (state == ST_TITLE && (arcade.state == ST_OPTION || arcade.state == ST_OPTION2))
        nes_ram[0x321] = 1;
    arcade.tick++;

    if (state == ST_TITLE) {
        arcade.wake = 0;
        out = 0;
        if (arcade.state == ST_TITLE && arcade.step == MENU && step == MENU + 1)
            arcade.credits--;                                 /* the game has started */
        else if (step <= MENU && arcade.shown != (arcade.credits > 0))
            title_text(arcade.shown = arcade.credits > 0);
        if (step != MENU) arcade.armed = 0;
        else {
            if (!(in & NES_START)) arcade.armed = 1;
            if (arcade.credits > 0) nes_ram[0x78] = 0x29;     /* wait for Start */
            if (arcade.credits > 0 && arcade.armed) out = in & NES_START;
        }
    } else if ((attract && arcade.wake) || arcade.leave) {
        out = arcade.tick & 4 ? NES_START : 0;                /* back to the title */
    } else if (!attract && !option) {
        arcade.wake = 0;
    }
    arcade.old = in;
    arcade.state = state;
    arcade.step = step;
    nes_pad[0] = out;
}

void game_mods(uint8_t *nes)
{
    static const uint8_t strips[] = { 0xB4, 0xF4 }; /* the three-strip routine */
    static const uint8_t jump[] = { 0x4C, 0xAD, 0xFF };
    /* Replaces the last split ($F56E), in unused space at $FFAD. */
    static const uint8_t code[] = {
        0xAE, 0x21, 0x03,       /* FFAD LDX $0321 */
        0xBC, 0xE0, 0xFF,       /*      LDY $FFE0,X   lines to the next split */
        0xF0, 0x11,             /*      BEQ $FFC6 */
        0x8C, 0x00, 0xC0,       /*      STY $C000 */
        0x8C, 0x01, 0xC0,       /*      STY $C001 */
        0xA9, 0xD0,             /*      LDA #$D0 */
        0x85, 0xA4,             /*      STA $A4       next split: $FFD0 */
        0xA9, 0xFF,             /*      LDA #$FF */
        0x85, 0xA5,             /*      STA $A5 */
        0x8D, 0x01, 0xE0,       /*      STA $E001 */
        0xA5, 0xB5,             /* FFC6 LDA $B5       2 pixels per frame, as before */
        0x0A,                   /*      ASL A */
        0x8D, 0x05, 0x20,       /* FFC9 STA $2005 */
        0x8D, 0x05, 0x20,       /*      STA $2005 */
        0x60,                   /*      RTS */
        0xA5, 0xB5,             /* FFD0 LDA $B5       3 pixels per frame */
        0x0A,                   /*      ASL A */
        0x18,                   /*      CLC */
        0x65, 0xB5,             /*      ADC $B5 */
        0x4C, 0xC9, 0xFF,       /*      JMP $FFC9 */
    };
    /* lines to the next split, which has to fall in the dark gap; 0 = none */
    static const uint8_t lines[7] = { 0, 0, 8, 0, 0, 8, 0 };
    int i;

    game = nes;
    arcade.shown = -1;
    five_stages();

    for (i = 2; i <= 5; i++) if (i != 4) put(nes + FIXED + 0xF4A6 + 2 * i, strips, 2);
    put(nes + FIXED + 0xF56E, jump, 3);
    put(nes + FIXED + 0xFFAD, code, sizeof code);
    put(nes + FIXED + 0xFFE0, lines, 7);

    /* The strips meet in a line of snow, as in stage 1's own artwork. */
    row(nes, 0x3F7F, 8, 5, 3);  /* stages 2 and 5: line 209 */
    row(nes, 0x3F87, 8, 2, 3);  /* line 222 */
    row(nes, 0x3F8F, 8, 3, 0);  /* line 231: a dark gap above the clouds */
    row(nes, 0x3F60, 6, 5, 3);  /* stage 3: line 209 */
    row(nes, 0x3F6D, 6, 2, 3);  /* line 222 */
}

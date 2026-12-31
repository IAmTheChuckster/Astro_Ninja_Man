/* Hardware check: shown when no game is packed into the ROM. */
#include "hw.h"

#define NINJA_X 64
#define NINJA_Y 512

static const char ninja[16][17] = {
    "......KKKK......", "....KKBBBBKK....", "...KBBBBBBBBK...", "..KBBBBBBBBBBK..",
    "..KRRRRRRRRRRKRR", "..KSSSSSSSSSSKR.", "..KSWKSSSSWKSKRR", "..KBBBBBBBBBBK..",
    "...KBBBBBBBBK...", "....KBBBBBBK....", "..KKBBRRRRBBKK..", ".KSKBBBBBBBBKSK.",
    ".KSKBBBBBBBBKSK.", "..K.KBBKKBBK.K..", "....KBBKKBBK....", "....KKK..KKK....",
};

static u16 colour(char c)
{
    switch (c) {
    case 'K': return 0x8000 | (2 << 10) | (2 << 5) | 5;
    case 'B': return 0x8000 | (6 << 10) | (12 << 5) | 27;
    case 'R': return 0x8000 | (29 << 10) | (5 << 5) | 6;
    case 'S': return 0x8000 | (30 << 10) | (23 << 5) | 17;
    case 'W': return 0xFFFF;
    default:  return 0;
    }
}

static void load_art(void)
{
    u16 *p;
    int x, y;
    list_begin();
    clip_screen(0);
    load_white();
    p = upload(NINJA_X, NINJA_Y, 32, 32);
    for (y = 0; y < 32; y++)
        for (x = 0; x < 32; x++)
            *p++ = colour(ninja[y >> 1][x >> 1]);
    blit_wait();
    list_run(0x20, 0x20);
    blit_wait();
}

/* One lamp per input: grey when up, green when pressed. */
static void lamp(int x, int y, u32 on) { fill(x, y, 10, 10, on ? 0x108020 : 0x282830); }

void test_screen(void)
{
    const int fb_y = FB_Y;
    int x = (SCREEN_W - 32) / 2, y = (SCREEN_H - 32) / 2, back = 0;
    u32 seen, frames = 0;

    load_art();
    ST->magic = MAGIC_TEST;
    seen = vblanks;

    for (;;) {
        u32 p1 = (u8)~PORT_D, sys = (u8)~PORT_C;
        int speed = (p1 & IN_A) ? 1 : 2, ox = FB_X(back), i;

        if (p1 & IN_LEFT)  x -= speed;
        if (p1 & IN_RIGHT) x += speed;
        if (p1 & IN_UP)    y -= speed;
        if (p1 & IN_DOWN)  y += speed;
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        if (x > SCREEN_W - 32) x = SCREEN_W - 32;
        if (y > SCREEN_H - 32) y = SCREEN_H - 32;

        list_begin();
        clip_screen(1);
        fill(ox, fb_y, SCREEN_W, SCREEN_H, 0x080818);
        /* 256x240: the area the NES picture will use */
        fill(ox + 32, fb_y, 256, SCREEN_H, 0x101038);
        lamp(ox + 60, fb_y + 200, p1 & IN_UP);
        lamp(ox + 60, fb_y + 224, p1 & IN_DOWN);
        lamp(ox + 48, fb_y + 212, p1 & IN_LEFT);
        lamp(ox + 72, fb_y + 212, p1 & IN_RIGHT);
        for (i = 0; i < 4; i++)
            lamp(ox + 100 + i * 14, fb_y + 212, p1 & (IN_A << i));
        lamp(ox + 180, fb_y + 212, sys & IN_START1);
        lamp(ox + 194, fb_y + 212, sys & IN_COIN1);
        draw(ATTR_TRANSPARENT, NINJA_X, NINJA_Y, ox + x, fb_y + y, 32, 32, NORMAL);
        list_run(ox, fb_y);

        blit_wait();
        while (vblanks == seen) ;
        seen = vblanks;
        BLIT_SCROLL_X = ox;
        BLIT_SCROLL_Y = fb_y;
        back ^= 1;

        ST->frames = ++frames;
        ST->vblanks = seen;
        ST->x = x; ST->y = y; ST->p1 = p1; ST->sys = sys;
    }
}

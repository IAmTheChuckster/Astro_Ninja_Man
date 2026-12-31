#ifndef HW_H
#define HW_H
#include "cv1000.h"

/* Fixed address 0x8C000800, read by the test scripts in tools/. */
struct status {
    u32 magic, frames, vblanks, x, y, p1, sys, fpga;
    u32 work, work_max, missed, ram_addr; /* game only: timer ticks, late frames, NES RAM */
    u32 sounds, last_sound;               /* sounds asked for so far, and the last one */
};
extern struct status status_ram;
#define ST ((volatile struct status *)UNCACHED(&status_ram))
#define MAGIC_TEST 0x414E4D31 /* test screen running */
#define MAGIC_GAME 0x414E4D47 /* game running */

extern volatile u32 vblanks;
void irq_enable(void);
void delay(u32 n);
u32 fpga_load(void);
void blitter_init(void);

/* Two frame buffers in VRAM. The blitter can spill 32 pixels past the clip. */
#define FB_X(n) ((n) ? 0x1A0 : 0x20)
#define FB_Y 0x20

extern u16 *lp; /* next word of the command list */
void list_begin(void);
void list_run(u32 fbx, u32 fby);
void blit_wait(void);
void clip_screen(int on);
u16 *upload(int x, int y, int w, int h); /* returns where to write the pixels */
#define ATTR_TRANSPARENT 0x0100
#define NORMAL 0x808080 /* tint: 0x80 is 100% */
void draw(u32 attr, int sx, int sy, int dx, int dy, int w, int h, u32 rgb);
#define WHITE_X 0
#define WHITE_Y 512
#define WHITE_N 64
void load_white(void);
void fill(int x, int y, int w, int h, u32 rgb);

void test_screen(void);
void game(const u8 *rom);
void sound_init(const u8 *nes_file);
void sound_frame(void);
#endif

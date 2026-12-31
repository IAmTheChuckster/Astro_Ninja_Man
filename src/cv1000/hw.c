/* CV1000 board support: interrupts, FPGA start-up, blitter commands. */
#include "hw.h"

struct status status_ram __attribute__((section(".status"))) = { .magic = 1 };
volatile u32 vblanks;

void irq_handler(void)
{
    BLIT_IRQACK |= 3;           /* read-modify-write, as Cave's handler does */
    BLIT_IRQACK = 2;
    (void)INTC_IRR0;
    INTC_IRR0 = 0xFB; /* clear IRQ2 */
    vblanks++;
}

void delay(u32 n) { while (n--) __asm__ volatile("nop"); }

void irq_enable(void)
{
    BLIT_IRQACK = 3;
    delay(100);
    BLIT_IRQACK = 2;            /* release vblank, keep "blitter done" off */
    INTC_IRR0 = 0;              /* forget anything from before */
    __asm__ volatile("ldc %0,sr" : : "r"(0x40000000));
}

/* ---- FPGA start-up ---- */

u32 fpga_load(void)
{
    const volatile u8 *src = (const volatile u8 *)(FPGA_BLOB + 8);
    u32 len, i;

    if (R32(FPGA_BLOB) != FPGA_MAGIC) return 0;
    len = R32(FPGA_BLOB + 4);

    BUS_SELECT = 0x01;
    BLIT_BASE = 0;
    PORT_J = 0x00;              /* reset the FPGA */
    delay(200);
    PORT_J = 0x08;
    delay(200);
    for (i = 0; i < len + 11; i++) { /* a few extra clocks finish start-up */
        u32 b = i < len ? src[i] : 0xFF, n;
        for (n = 0; n < 8; n++, b >>= 1) {
            u32 v = ((b & 1) << 5) | 0x08;
            PORT_J = v;
            PORT_J = v | 0x10;
            PORT_J = v;
        }
    }
    while (!(PORT_J & 0x40)) ;  /* configuration done */
    BUS_SELECT = 0xFE;
    delay(0x40000);
    return 1;
}

void blitter_init(void)
{
    BLIT_STATUS = 0;
    BLIT_INIT = 1;
    while (BLIT_STATUS & 2) ;
    BLIT_STATUS = 1;
    BLIT_SCROLL_X = 0;
    BLIT_SCROLL_Y = 0;
    BLIT_OFFSET_1 = 16;
    BLIT_OFFSET_2 = 8;
    BLIT_BRIGHT = 0;
    BLIT_CONTRAST = 0x1F;
    BLIT_ENABLE = 1;
}

/* ---- Blitter command list ---- */

/* The blitter fetches 64-byte blocks from one SDRAM row, so the list must start
 * on a block boundary. MAME does not care; the MiSTer core does. */
static u16 list_mem[0x80000] __attribute__((aligned(1024)));
u16 *lp;

void list_begin(void) { lp = UNCACHED(list_mem); }

void list_run(u32 fbx, u32 fby)
{
    *lp++ = 0xF000;
    *lp++ = 0;
    BLIT_CLIP_X = fbx;
    BLIT_CLIP_Y = fby;
    BLIT_LIST = (u32)UNCACHED(list_mem);
    BLIT_EXEC = 1;
    delay(20);                  /* let the busy flag come up */
}

void blit_wait(void) { while (!(BLIT_STATUS & 0x10)) ; }

void clip_screen(int on) { *lp++ = 0xC000; *lp++ = on; }

u16 *upload(int x, int y, int w, int h)
{
    u16 *p;
    *lp++ = 0x2000; *lp++ = 0;
    *lp++ = 0x9999; *lp++ = 0x9999;
    *lp++ = x; *lp++ = y; *lp++ = w - 1; *lp++ = h - 1;
    p = lp;
    lp += w * h;
    return p;
}

void draw(u32 attr, int sx, int sy, int dx, int dy, int w, int h, u32 rgb)
{
    *lp++ = 0x1000 | attr;
    *lp++ = 0xFFFF;
    *lp++ = sx; *lp++ = sy; *lp++ = dx; *lp++ = dy;
    *lp++ = w - 1; *lp++ = h - 1;
    *lp++ = rgb >> 16;
    *lp++ = rgb & 0xFFFF;
}

/* A 64x64 white block in VRAM, tinted to fill rectangles. */
void load_white(void)
{
    u16 *p = upload(WHITE_X, WHITE_Y, WHITE_N, WHITE_N);
    int i;
    for (i = 0; i < WHITE_N * WHITE_N; i++) p[i] = 0xFFFF;
}

void fill(int x, int y, int w, int h, u32 rgb)
{
    int i, j;
    for (j = 0; j < h; j += WHITE_N)
        for (i = 0; i < w; i += WHITE_N)
            draw(0, WHITE_X, WHITE_Y, x + i, y + j,
                 w - i < WHITE_N ? w - i : WHITE_N,
                 h - j < WHITE_N ? h - j : WHITE_N, rgb);
}

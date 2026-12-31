/* Runs the game's own sound driver, one sound at a time, outside the game.
 * Included by convert.c after nes.c, whose CPU and memory it uses. */

#define DRV_PLAY  0x8003      /* A = sound number */
#define DRV_INIT  0x8000
#define DRV_FRAME 0x800C
#define FRAME_DOTS (262 * 341) /* one NES frame, give or take a dot */

#define DRV_TICK  0x8EBA      /* the driver gets here once per beat of the song */

static u32 drv_frame;         /* frames since the sound started */
static void on_tick(void);

/* JSR to the driver and run until it returns. */
static void drv_call(u32 addr, u32 a)
{
    r_a = a; r_x = r_y = 0; r_s = 0xFD; r_i = 4;
    nes_ram[0x1FF] = 0x07; nes_ram[0x1FE] = 0xFE; /* returns to $07FF */
    r_pc = addr;
    while (r_pc != 0x07FF) {
        if (r_pc == DRV_TICK) on_tick();
        cpu_run(clk + 1);
    }
}

static void drv_reset(const u8 *rom)
{
    nes_init(rom);
    line = 250;               /* nothing to draw */
    m_sel = 0xC7;             /* driver at $8000, samples at $C000 */
    prg_sync();
    clk = 0; dmc_on = 0; dmc_next = -100000; dmc_left = 0; dmc_ctrl = 0;
    drv_frame = 0;
    nes_ram[0xFF] = 0x0F;
    drv_call(DRV_INIT, 0);
}

/* The driver's work for one frame; ends exactly one frame later. */
static void drv_step(void)
{
    drv_call(DRV_FRAME, 0);
    while (dmc_on && dmc_next < FRAME_DOTS) dmc_fetch();
    dmc_next = dmc_on ? dmc_next - FRAME_DOTS : -100000;
    clk = 0;
    drv_frame++;
}

static u32 drv_ptr(int track) { return nes_ram[0xD4 + track * 2] | nes_ram[0xD5 + track * 2] << 8; }

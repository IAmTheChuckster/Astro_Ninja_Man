#include "hw.h"

int main(void)
{
    const u8 *rom = (const u8 *)NES_BLOB;
    ST->fpga = fpga_load();
    blitter_init();
    irq_enable();
    if (R32(NES_BLOB) == 0x4E45531A) game(rom);
    test_screen();
    return 0;
}

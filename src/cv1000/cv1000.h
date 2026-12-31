/* CV1000 hardware registers (uncached addresses). */
#ifndef CV1000_H
#define CV1000_H
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define R8(a)  (*(volatile u8 *)(a))
#define R16(a) (*(volatile u16 *)(a))
#define R32(a) (*(volatile u32 *)(a))
#define UNCACHED(p) ((void *)((u32)(p) | 0x20000000))

/* SH7709S */
#define INTC_IRR0  R8(0xA4000004)
#define PORT_C     R8(0xA4000124) /* coins, starts, active low */
#define PORT_D     R8(0xA4000126) /* player 1, active low */
#define PORT_J     R8(0xA4000130) /* FPGA configuration pins */
#define PORT_L     R8(0xA4000134) /* player 2, active low */

/* Blitter FPGA */
#define BLIT_BASE     R8(0xB8000000)
#define BLIT_EXEC     R32(0xB8000004)
#define BLIT_LIST     R32(0xB8000008)
#define BLIT_STATUS   R32(0xB8000010) /* bit 4: idle */
#define BLIT_SCROLL_X R32(0xB8000014)
#define BLIT_SCROLL_Y R32(0xB8000018)
#define BLIT_INIT     R32(0xB800001C)
/* Bit 0 holds the vblank interrupt off, bit 1 the "blitter done" one. Both are
 * set at power-on; MAME ignores this, the real chip and MiSTer do not. */
#define BLIT_IRQACK   R32(0xB8000024)
#define BLIT_CONTRAST R32(0xB8000030)
#define BLIT_BRIGHT   R32(0xB8000034)
#define BLIT_OFFSET_1 R32(0xB8000038)
#define BLIT_OFFSET_2 R32(0xB800003C)
#define BLIT_CLIP_X   R32(0xB8000040)
#define BLIT_CLIP_Y   R32(0xB8000044)
#define BLIT_ENABLE   R32(0xB8000048)

/* Shared NAND/FPGA bus select */
#define BUS_SELECT    R8(0xB0C00002)

/* Player bits, after inverting */
#define IN_UP    0x01
#define IN_DOWN  0x02
#define IN_LEFT  0x04
#define IN_RIGHT 0x08
#define IN_A     0x10
#define IN_B     0x20
#define IN_C     0x40
#define IN_D     0x80
/* Port C bits, after inverting */
#define IN_SERVICE 0x01
#define IN_TEST   0x02
#define IN_COIN1  0x04
#define IN_COIN2  0x08
#define IN_START1 0x10

/* Written by tools/make_rom.py: magic, length, then the bitstream. */
#define FPGA_BLOB  0xA0300000
#define FPGA_MAGIC 0x46504741

/* The iNES file, also placed by tools/make_rom.py. */
#define NES_BLOB   0xA0100000

/* Timer 0, used to measure speed */
#define TMU_TSTR  R8(0xFFFFFE92)
#define TMU_TCOR0 R32(0xFFFFFE94)
#define TMU_TCNT0 R32(0xFFFFFE98)
#define TMU_TCR0  R16(0xFFFFFE9C)

#define SCREEN_W 320
#define SCREEN_H 240
#endif

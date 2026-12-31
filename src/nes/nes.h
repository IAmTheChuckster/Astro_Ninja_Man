/* NES core for one MMC3 game. Portable C: runs on the CV1000 and on a PC. */
#ifndef NES_H
#define NES_H
#include <stdint.h>

enum { NES_A = 0x01, NES_B = 0x02, NES_SELECT = 0x04, NES_START = 0x08,
       NES_UP = 0x10, NES_DOWN = 0x20, NES_LEFT = 0x40, NES_RIGHT = 0x80 };

#define NES_PRG_SIZE 0x80000
#define NES_CHR_SIZE 0x40000

extern uint8_t nes_ram[0x800];
extern uint8_t nes_pad[2];          /* buttons for the next controller read */
extern uint32_t nes_nmi_count;

/* rom: iNES file, 16-byte header included. Returns 0 if it is not usable. */
int nes_init(const uint8_t *rom);
void game_mods(uint8_t *rom);  /* our changes to the game; before nes_init */
/* Sets nes_pad[0] for the next frame from the cabinet's controls: NES pad bits,
 * with Select as the coin switch and Up + Down together as the TEST button. */
#define GAME_TEST (NES_UP | NES_DOWN)
void game_input(uint8_t in);

/* Runs one video frame, from vblank to vblank.
 *
 * PC build: out gets 256x240 pixels in the CV1000's format (opaque bit, then 5
 * bits each of red, green and blue).
 *
 * NES_BLITTER build: out is unused. The picture is sent as draw commands, in
 * drawing order, through the vid_ functions. Lines that change half way across
 * use one state for the whole line, and sprite 0 hits are not reported (the
 * game does not use them). */
void nes_frame(uint16_t *out);

#ifdef NES_BLITTER
extern const uint8_t *nes_chr;      /* pattern data, 16 bytes per tile */
/* Colours are NES colour numbers. Returns a handle for vid_tile. */
int vid_palette(int c1, int c2, int c3);
void vid_fill(int x, int y, int w, int h, int colour);
void vid_dot(int x, int y, int w, uint16_t rgb);   /* 5 bits per colour */
/* Part of a tile: w x h pixels from (sx, sy), as it looks after flipping. */
#define VID_FLIP_X 1
#define VID_FLIP_Y 2
void vid_tiles_changed(int first, int count);
void vid_tile(int palette, uint32_t tile, int sx, int sy, int x, int y, int w, int h, int flip);
#endif

#ifdef NES_SOUND
/* Called when the game calls its sound driver: call is 0 for init, 3 to play
 * sound a, 6 to stop the song, 9 to stop the effects. Needs opcode 2 in place
 * of the JMPs at $8000 + call. */
void nes_sound(int call, int a);
int nes_bank_a000(void);      /* PRG bank at $A000 */
#endif

#ifdef NES_HOOKS
void nes_on_nmi(uint32_t cycles);
#endif
#endif

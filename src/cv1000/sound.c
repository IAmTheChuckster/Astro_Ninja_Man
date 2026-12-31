/* Plays the recordings made by src/sound/convert.c on the YMZ770 whenever the
 * game asks its own sound driver for something. The driver keeps running, so
 * the game still sees when a song is over, but nobody hears it.
 *
 * The song has channels of its own, so effects never cut it. A looping song is an
 * intro on one channel and a loop on the next; the chip's sequencer starts the
 * loop when the intro is over. The two effect
 * tracks behave as on the NES: a new effect replaces the old one on its track.
 * The two big explosions of a boss are the exception: they have a channel of their
 * own. On the NES they share the second track with every hit and small explosion,
 * and either get cut off by the next one or, while a sound of top priority plays,
 * do not start at all.
 * The other users have several channels each and take the next one for every new sound,
 * because a channel that is busy finishes its block (up to 72 ms) first. */
#include "hw.h"
#include "../nes/nes.h"
#include "../sound/sounds.h"

#define YMZ_REG  R8(0xB0400000)
#define YMZ_DATA R8(0xB0400001)

#define KEY_OFF  0
#define KEY_ON   2
#define SEQ_NUMBER 0x80
#define SEQ_KEY    0x81
#define DRIVER   (16 + 62 * 0x2000)  /* in the iNES file */

static const u8 *rom;
static const u8 first[4] = { 0, SOUND_SONG_CHANNELS, 6, 5 }, count[4] = { SOUND_SONG_CHANNELS, 2, 2, 1 };  /* song, effect track 1, 2, explosions */
static u8 turn[4];
static u8 level[8];
static int fade;              /* frames left of the song's fade-out */

static void ymz(int reg, int v)
{
    YMZ_REG = reg;
    YMZ_DATA = v;
    delay(20);                /* the chip takes writes from a short queue */
}

static int channel(int user) { return first[user] + turn[user]; }

static void next(int user) { if (++turn[user] == count[user]) turn[user] = 0; }

static void stop(int user)
{
    int i;
    if (user) { ymz(0x43 + 4 * channel(user), KEY_OFF); return; }
    fade = 0;
    ymz(SEQ_KEY, KEY_OFF);    /* first, or it could still start the loop */
    for (i = 0; i < SOUND_SONG_CHANNELS; i++) ymz(0x43 + 4 * i, KEY_OFF);
}

#define BOSS_EXPLODES(a) ((a) == 25 || (a) == 31)

/* Full volume, or 0.07 dB less every other time: a channel that was cut off only
 * forgets the old sound when its volume changes. */
static void prepare(int c)
{
    level[c] ^= 1;
    ymz(0x41 + 4 * c, 0x80 - level[c]);
    ymz(0x42 + 4 * c, 8);     /* centre */
}

static void start(int user, int phrase)
{
    int c;
    stop(user);
    next(user);
    c = channel(user);
    prepare(c);
    ymz(0x40 + 4 * c, phrase);
    ymz(0x43 + 4 * c, KEY_ON);
}

static void start_looping_song(int n)
{
    int c;
    stop(0);
    next(0);                  /* neither the old intro nor the old loop is here */
    c = channel(0);
    prepare(c);
    next(0);                  /* the loop's channel */
    prepare(channel(0));
    ymz(SEQ_NUMBER, SOUND_SEQUENCE(n, c));
    ymz(SEQ_KEY, KEY_ON);
}

/* The game stops the stage song dead when the boss warning sign appears, and
 * starts the boss song 144 frames later. Here the song fades out in between.
 * All warnings are one boss script, bank 45 $B68B, that begins with the stop;
 * $0384 is the script pointer. Other stops (boss beaten, game over) stay as
 * they are. */
#define FADE_FRAMES 138

static int warning_sign(void)
{
    return nes_bank_a000() == 45 && nes_ram[0x384] == 0x8B && nes_ram[0x385] == 0xB6;
}

/* Once a frame, before the game runs. The square makes it sound even. */
void sound_frame(void)
{
    int i, v;
    if (!fade) return;
    if (!--fade) { stop(0); return; }
    v = 0x7F * fade * fade / (FADE_FRAMES * FADE_FRAMES);
    for (i = 0; i < SOUND_SONG_CHANNELS; i++) ymz(0x41 + 4 * i, v); /* the loop may only just start */
}

static void levels(void)
{
    ymz(0, 0);                /* not muted */
    ymz(2, 0x30);             /* no boost, limiter as Cave sets it */
    ymz(1, 0x80);
}

void sound_init(const u8 *nes_file)
{
    int i;
    u32 from = vblanks;
    while (vblanks - from < 4) ; /* the chip ignores writes for 16 ms after reset */
    rom = nes_file;
    for (i = 0; i < 8; i++) {
        ymz(0x43 + 4 * i, KEY_OFF);
        ymz(0x81 + 16 * i, KEY_OFF);
    }
    levels();
}

void nes_sound(int call, int a)
{
    switch (call) {
    case 0: stop(0); stop(1); stop(2); stop(3); break;
    case 6:
        if (warning_sign()) fade = FADE_FRAMES;
        else if (!fade) stop(0);
        break;
    case 9: stop(1); stop(2); stop(3); break;
    case 3:
        if (a >= SOUNDS) break;
        ST->sounds++;
        ST->last_sound = a;
        if (a < SOUND_FIRST_EFFECT) {
            levels();
            if (SOUND_LOOPS(a)) start_looping_song(a);
            else start(0, a * 2);
        } else if (BOSS_EXPLODES(a)) {
            start(3, a * 2 + 1);
        } else {
            /* the driver's own rule: a busy first track gives way to equal or higher priority */
            const u8 *e = rom + DRIVER + 0xFD4 + a * 4;
            const u8 *h = rom + 16 + e[2] * 0x2000 + ((e[0] | e[1] << 8) & 0x1FFF);
            if (nes_ram[0xDF] && e[3] < nes_ram[0x6D8]) break;
            if (h[2] | h[3]) start(1, a * 2);
            if (h[0] > 1 && (h[4] | h[5])) start(2, a * 2 + 1);
        }
        break;
    }
}

/* Turns the game's music and effects into the YMZ770's sound ROM (u23 + u24).
 *
 * Built once, as WebAssembly (sound.wasm), and used by both the web page and
 * patch.py, so that both make the same files.
 *
 * Every sound is played alone by the game's own driver. Songs become an intro
 * and a loop; the two effect tracks of the driver become one recording each. */
typedef __SIZE_TYPE__ size_t;
void *memset(void *d, int c, size_t n) { unsigned char *p = d; while (n--) *p++ = c; return d; }
void *memcpy(void *d, const void *s, size_t n) { unsigned char *p = d; const unsigned char *q = s; while (n--) *p++ = *q++; return d; }

#define NES_APU_HOOK
#include "../nes/nes.c"
#include "driver.h"
#include "apu.h"
#include "amm.h"
#include "sounds.h"

#define EXPORT(name) __attribute__((export_name(#name))) name

#define ROM_SIZE 0x800000
#define RATE 32000
#define BOARD_HZ 60.024       /* the game runs at the board's frame rate */
#define FRAME_CYCLES (FRAME_DOTS / 3.0)
#define MAX_SAMPLES (RATE * 150)
#define OVER 8
#define TAPS 384              /* low-pass filter, at 8 times the final rate */
#define HISTORY 480
#define FRAME_BYTES 640       /* most for one 36 ms frame */
#define TAIL 16               /* slots the decoder's filter takes to fall silent */
#define EARLY 7               /* slots cut off to make up for the decoder's delay */

static u8 nesrom[16 + NES_PRG_SIZE + NES_CHR_SIZE], ymz[ROM_SIZE];
static float pcm_mem[HISTORY + MAX_SAMPLES + 2 * SLOTS * SLOT], *const pcm = pcm_mem + HISTORY;
static u32 pcm_n, pcm_max;
static float ring[2 * TAPS];
static double fir[TAPS];
static u32 ring_n;
static double dc; static int dc_set;

/* ---- 8 x 32 kHz down to 32 kHz ---- */

static void bin_out(double v)
{
    int i = ring_n % TAPS;
    ring[i] = ring[i + TAPS] = v;
    if (!dc_set) { for (i = 0; i < 2 * TAPS; i++) ring[i] = v; dc = v; dc_set = 1; }
    ring_n++;
    /* the filter is centred on the output sample */
    if (ring_n >= TAPS / 2 && (ring_n - TAPS / 2) % OVER == 0 && pcm_n < pcm_max) {
        const float *p = ring + ring_n % TAPS;
        double t = 0;
        for (i = 0; i < TAPS; i++) t += p[i] * fir[i];
        dc += (t - dc) * 0.00728;      /* the console's own high-pass, 37 Hz */
        pcm[pcm_n++] = (t - dc) * SOUND_GAIN;
    }
}

static void fir_init(void)
{
    int i;
    double sum = 0;
    for (i = 0; i < TAPS; i++) {
        double x = i - (TAPS - 1) / 2.0, w = 2 * PI * 14600 / (RATE * OVER);
        double u = 2 * PI * (i + 0.5) / TAPS;
        fir[i] = sin_(x * w - 2 * PI * (s32)(x * w / (2 * PI))) / x * (0.42 - 0.5 * cos_(u) + 0.08 * cos_(2 * u));
        sum += fir[i];
    }
    for (i = 0; i < TAPS; i++) fir[i] /= sum;
}

/* ---- finding the loop of a song ---- */

#define MAX_TICKS 30000
#define KEY 15
static struct { u8 k[KEY]; int f; } tick[MAX_TICKS];
static int ticks;

static void on_tick(void)
{
    int i;
    if (recording || ticks == MAX_TICKS) return;
    memcpy(tick[ticks].k, nes_ram + 0xD4, 10);
    for (i = 0; i < 5; i++) tick[ticks].k[10 + i] = nes_ram[0xE2 + 2 * i];
    tick[ticks++].f = drv_frame;
}

static int same(int a, int b)
{
    int i;
    for (i = 0; i < KEY; i++) if (tick[a].k[i] != tick[b].k[i]) return 0;
    return 1;
}

static int playing(int from, int to)
{
    for (; from < to; from++) if (drv_ptr(from) >> 8) return 1;
    return 0;
}

/* Returns the length in frames; *loop is the frame it goes back to, or -1. */
static u32 measure(int n, int from, int to, int *loop)
{
    int lag, i = 0;
    recording = 0;
    ticks = 0;
    *loop = -1;
    drv_reset(nesrom);
    drv_call(DRV_PLAY, n);
    while (ticks < MAX_TICKS) {
        drv_step();
        if (!playing(from, to)) return drv_frame;
        if (drv_frame > MAX_TICKS * 2) return 0;
    }
    for (lag = 16; lag < ticks / 2; lag++) {
        for (i = ticks - 1; i >= lag && same(i, i - lag); i--) ;
        if (i < ticks / 2) break;
    }
    if (lag >= ticks / 2) return 0;
    *loop = tick[i - lag + 1].f;
    return tick[i + 1].f;
}

/* Record one sound. Silences all effect tracks but the wanted one. */
static void record(int n, int track, double samples_per_frame, u32 samples)
{
    recording = 1;
    memset(pcm_mem, 0, sizeof pcm_mem);
    pcm_n = 0; pcm_max = samples; ring_n = 0; dc_set = 0;
    line = 250; clk = 0;
    apu_reset(FRAME_CYCLES / samples_per_frame / OVER);
    drv_reset(nesrom);
    drv_call(DRV_PLAY, n);
    if (track >= 0) nes_ram[0xD4 + 2 * (track ^ 3)] = nes_ram[0xD5 + 2 * (track ^ 3)] = 0; /* 5 <-> 6 */
    while (pcm_n < samples) {
        drv_step();
        apu_now = (s32)(drv_frame * (double)FRAME_DOTS / 3);
        apu_run(apu_now);
    }
}

/* ---- packing ---- */

static u32 rom_at;
static double slot[SLOTS][32];

/* The last `tail` slots are silent: the decoder's own delay rings out in them. */
static void phrase(int id, u32 from, u32 slots, u32 tail)
{
    u32 done = 0;
    rom_at = (rom_at + 3) & ~3;
    ymz[id * 4] = 0x40; ymz[id * 4 + 1] = rom_at >> 16; ymz[id * 4 + 2] = rom_at >> 8; ymz[id * 4 + 3] = rom_at;
    bits_out = ymz;
    bit_pos = rom_at * 8;
    while (done < slots) {
        int n = slots - done > SLOTS ? SLOTS : slots - done, i;
        for (i = 0; i < n; i++) {
            if (done + i < slots - tail) analyse(pcm + from + (done + i) * SLOT, slot[i]);
            else memset(slot[i], 0, sizeof slot[i]);
        }
        if (rom_at + FRAME_BYTES + 16 > ROM_SIZE) { rom_at = ROM_SIZE; return; }
        memset(ymz + (bit_pos >> 3), 0, FRAME_BYTES + 8);
        frame(slot, n, FRAME_BYTES * 8);
        rom_at = bit_pos >> 3;
        done += n;
    }
    put(0xFFF0, 16);
    rom_at = bit_pos >> 3;
}

/* A chip only sees the end of a recording when its last frame is not full. */
static u32 not_full(u32 slots) { return slots % SLOTS ? slots : slots + 1; }

/* A song that loops is started by the chip's own sequencer, because the start of
 * the loop has to follow the intro to the sample. The loop gets a channel of its
 * own: a looping channel always goes back to the phrase it was started with
 * (MAME would look at the phrase register again; the MiSTer core does not).
 * Every pair of the sequence takes one sample; the wait is 32 * (timer + 1). */
static void sequence(int id, int song, int channel, u32 intro)
{
    int c = 0x40 + 4 * channel, d = 0x40 + 4 * ((channel + 1) % SOUND_SONG_CHANNELS), i;
    u32 timer = intro - 2;
    u8 *p = ymz + rom_at;
    ymz[0x400 + id * 4 + 1] = rom_at >> 16; ymz[0x400 + id * 4 + 2] = rom_at >> 8; ymz[0x400 + id * 4 + 3] = rom_at;
#define SET(r, v) (*p++ = (r), *p++ = (v))
    SET(0x82, timer >> 8);
    SET(0x83, timer);
    SET(c, song * 2);
    SET(c + 3, 2);                                      /* intro on */
    for (i = 0; i < 31; i++) SET(d, song * 2 + 1);      /* fills up to a multiple of 32 */
    SET(0x0E, 0);                                       /* wait */
    SET(d + 3, 3);                                      /* loop on */
    SET(0x0F, 0);
#undef SET
    rom_at = p - ymz;
}

/* ---- interface ---- */

u8 *EXPORT(rom_in)(void) { return nesrom; }
u8 *EXPORT(rom_out)(void) { return ymz; }
float *EXPORT(pcm_out)(void) { return pcm; }
u32 EXPORT(pcm_count)(void) { return pcm_n; }
u32 EXPORT(rom_used)(void) { return rom_at; }
int EXPORT(sound_count)(void) { return SOUNDS; }

void EXPORT(begin)(void)
{
    int i;
    memset(ymz, 0xFF, ROM_SIZE);
    memset(ymz, 0, 0x800);
    /* unused phrases and sequences point at an end mark */
    for (i = 0; i < 512; i++) { ymz[i * 4 + 2] = 0x08; ymz[i * 4 + 3] = i < 256 ? 0 : 4; }
    ymz[0x800] = 0xFF; ymz[0x801] = 0xF0; ymz[0x804] = 0x0F; ymz[0x805] = 0;
    rom_at = 0x808;
    amm_init();
    fir_init();
}

/* Convert sound n; returns 0 if something is wrong. */
int EXPORT(convert)(int n)
{
    int loop, t;
    u32 len;
    if (n >= SOUND_FIRST_EFFECT) {
        for (t = 5; t < 7; t++) {
            double spf = RATE / BOARD_HZ;
            drv_reset(nesrom);
            drv_call(DRV_PLAY, n);
            if (!(drv_ptr(t) >> 8)) continue;
            len = measure(n, t, t + 1, &loop);
            if (!len || loop >= 0) return 0;
            len = not_full((u32)(len * spf) / SLOT + 16);
            record(n, t, spf, len * SLOT);
            phrase(n * 2 + t - 5, EARLY * SLOT, not_full(len - EARLY), 0);
        }
        return rom_at < ROM_SIZE;
    }
    len = measure(n, 0, 5, &loop);
    if (!len) return 0;
    if (loop < 0) {
        double spf = RATE / BOARD_HZ;
        len = (u32)(len * spf) / SLOT + 16;
        record(n, -1, spf, len * SLOT);
        phrase(n * 2, EARLY * SLOT, not_full(len - EARLY), 0);
    } else {
        /* Stretch time a hair so that the loop is a whole number of slots. */
        u32 frames = len - loop, slots = not_full((u32)(frames * (RATE / BOARD_HZ) / SLOT + 0.5)), intro;
        double spf = (double)slots * SLOT / frames;
        intro = (u32)(loop * spf) / SLOT + 1;
        if (intro < SOUND_MIN_INTRO) intro = SOUND_MIN_INTRO;
        intro += EARLY;
        record(n, -1, spf, (intro + slots) * SLOT);
        len = not_full(intro - EARLY + TAIL);
        phrase(n * 2, EARLY * SLOT, len, len - (intro - EARLY));
        phrase(n * 2 + 1, intro * SLOT, slots, 0);
        for (t = 0; t < SOUND_SONG_CHANNELS; t++) sequence(SOUND_SEQUENCE(n, t), n, t, intro - EARLY);
    }
    return rom_at < ROM_SIZE;
}

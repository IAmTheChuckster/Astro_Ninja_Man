/* stems GAME.nes SONG SECONDS LOW_HZ OUT
 *
 * Plays one song with the game's own sound driver and records every channel by
 * itself. OUT.f32: 32 kHz floats, 7 per sample (order in apu_stems.h).
 * OUT.txt: per frame, what each channel is doing:
 *   pulse 1 Hz and volume, pulse 2 Hz and volume, triangle Hz, noise volume, sample level */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define NES_APU_HOOK
#include "../../src/nes/nes.c"
#include "../../src/sound/driver.h"
#include "apu_stems.h"

#define RATE 32000
#define OVER 8
#define TAPS 384
#define CPU_HZ 1789773.0

static u8 rom_file[16 + NES_PRG_SIZE + NES_CHR_SIZE];
static float ring[STEMS][2 * TAPS];
static double fir[TAPS], dc[STEMS];
static unsigned ring_n, samples_done, samples_wanted;
static FILE *out;

static void on_tick(void) { }

static void bin_out(const double *v)
{
    int i = ring_n % TAPS, s, k;
    for (s = 0; s < STEMS; s++) {
        if (!ring_n) { for (k = 0; k < 2 * TAPS; k++) ring[s][k] = v[s]; dc[s] = v[s]; }
        ring[s][i] = ring[s][i + TAPS] = v[s];
    }
    ring_n++;
    if (ring_n < TAPS / 2 || (ring_n - TAPS / 2) % OVER || samples_done == samples_wanted) return;
    float frame[STEMS];
    for (s = 0; s < STEMS; s++) {
        const float *p = ring[s] + ring_n % TAPS;
        float t = 0;
        for (k = 0; k < TAPS; k++) t += p[k] * (float)fir[k];
        dc[s] += (t - dc[s]) * 0.00728;   /* the console's own high-pass, 37 Hz */
        frame[s] = t - dc[s];
    }
    fwrite(frame, sizeof frame, 1, out);
    samples_done++;
}

static double hz(int period, int steps) { return CPU_HZ / (steps * (period + 1)); }

int main(int argc, char **argv)
{
    char name[512];
    int i, song = atoi(argv[2]);
    double sum = 0;
    FILE *f = fopen(argv[1], "rb"), *log;
    if (!f || fread(rom_file, 1, sizeof rom_file, f) != sizeof rom_file) return 1;
    fclose(f);
    samples_wanted = atof(argv[3]) * RATE;
    low_period = CPU_HZ / 16 / atof(argv[4]) - 1;
    snprintf(name, sizeof name, "%s.f32", argv[5]); out = fopen(name, "wb");
    snprintf(name, sizeof name, "%s.txt", argv[5]); log = fopen(name, "w");
    for (i = 0; i < TAPS; i++) {
        double x = i - (TAPS - 1) / 2.0, u = 2 * M_PI * (i + 0.5) / TAPS;
        fir[i] = sin(x * 2 * M_PI * 14600 / (RATE * OVER)) / x * (0.42 - 0.5 * cos(u) + 0.08 * cos(2 * u));
        sum += fir[i];
    }
    for (i = 0; i < TAPS; i++) fir[i] /= sum;
    line = 250; clk = 0; recording = 1;
    apu_reset(CPU_HZ / (RATE * OVER));
    drv_reset(rom_file);
    drv_call(DRV_PLAY, song);
    while (samples_done < samples_wanted) {
        drv_step();
        apu_now = drv_frame * (double)FRAME_DOTS / 3;
        apu_run(apu_now);
        for (i = 0; i < 2; i++)
            fprintf(log, "%.1f %d ", hz(pu[i].period, 16), pu[i].len && pu[i].period >= 8 ? env_out(pu[i].constant, pu[i].vol, pu[i].env) : 0);
        fprintf(log, "%.1f %d %d\n", tri.len && tri.linear ? hz(tri.period, 32) : 0, noi.len ? env_out(noi.constant, noi.vol, noi.env) : 0, dmc.level);
    }
    printf("song %d: %d samples ended, %d were cut off\n", song, dmc_ends, dmc_cuts);
    return 0;
}

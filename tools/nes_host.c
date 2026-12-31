/* Runs the NES core on the PC and logs it for comparison with Mesen.
 *   nes_host rom.nes inputs.txt frames out.bin [picture_every picture_dir]
 * Or, for comparison with the CV1000 build: inputs are one byte per frame, RAM
 * is logged after every frame, and every picture goes to one file:
 *   nes_host rom.nes pads.bin frames out.bin replay pictures.bin */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/nes/nes.h"

static FILE *log_f;
static uint16_t pic[240][256];
static int sched_n[4096], sched_v[4096], sched_len, sched_at;

void nes_on_nmi(uint32_t cycles)
{
    if (!log_f) return;
    fwrite(&cycles, 4, 1, log_f);
    fwrite(nes_ram, 1, sizeof nes_ram, log_f);
    static int next_pad;
    nes_pad[0] = next_pad; /* Mesen polls just before the interrupt, so its input lands one frame later */
    while (sched_at < sched_len && sched_n[sched_at] <= (int)nes_nmi_count) next_pad = sched_v[sched_at++];
}

int main(int argc, char **argv)
{
    static uint8_t rom[0x100000];
    int frames = atoi(argv[3]), every = argc > 5 ? atoi(argv[5]) : 0;
    FILE *f = fopen(argv[1], "rb");
    if (!f || !fread(rom, 1, sizeof rom, f)) return puts("bad rom"), 1;
#ifdef GAME_MODS
    game_mods(rom);
#endif
    if (!nes_init(rom)) return puts("bad rom"), 1;
    fclose(f);
    if (argc > 5 && !strcmp(argv[5], "replay")) {
        FILE *in = fopen(argv[2], "rb"), *out = fopen(argv[4], "wb"), *pics = fopen(argv[6], "wb");
        for (int i = 0; i < frames; i++) {
#ifdef GAME_MODS
            game_input(fgetc(in));
#else
            nes_pad[0] = fgetc(in);
#endif
            nes_frame(pic[0]);
            fwrite(nes_ram, 1, sizeof nes_ram, out);
            fwrite(pic, 1, sizeof pic, pics);
        }
        fclose(out); fclose(pics);
        return 0;
    }
    if ((f = fopen(argv[2], "r"))) {
        while (fscanf(f, "%d %d", &sched_n[sched_len], &sched_v[sched_len]) == 2) sched_len++;
        fclose(f);
    }
    log_f = fopen(argv[4], "wb");
    uint32_t last = 0;
    for (int i = 0; i < frames; i++) {
        nes_frame(pic[0]);
        /* the finished picture came before this interrupt; Mesen counts it as the previous one */
        if (every && nes_nmi_count != last && (nes_nmi_count - 1) % every == 0) {
            char name[512];
            snprintf(name, sizeof name, "%s/h%06u.idx", argv[6], nes_nmi_count - 1);
            f = fopen(name, "wb");
            fwrite(pic, 1, sizeof pic, f);
            fclose(f);
        }
        last = nes_nmi_count;
    }
    fclose(log_f);
    return 0;
}

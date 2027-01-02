/* Copy of src/sound/apu.h that keeps the channels apart (see STEMS).
 *
 * NES sound chip, event by event. Times are CPU cycles since the sound began.
 * The output level is averaged into bins at 8 times the final sample rate. */

typedef struct {
    u8 duty, step, vol, constant, loop, env, envdiv, envstart, len, on, mute;
    u8 sweep, swdiv, swreload, id, low;
    u16 period;
    s32 next;
} Pulse;

static Pulse pu[2];
static struct { u8 step, reg, linear, reload, len, on; u16 period; s32 next; } tri;
static struct { u8 vol, constant, loop, env, envdiv, envstart, len, on, mode, rate; u16 lfsr; s32 next; } noi;
static struct { u8 level, rate, bits, shift, loop, silent, have, buf; u16 addr, left, reg_addr, reg_len; s32 next; } dmc;
static int fc_step; static s32 fc_base;
static s32 apu_now;
static int recording;         /* off while a sound is only being measured */
/* pulse 1, pulse 2, the low notes of each, triangle, noise, samples */
enum { P1, P2, P1_LOW, P2_LOW, TRI, NOISE, DMC, STEMS };
static int low_period = 9999; /* a pulse note with a longer period than this is a low note */
/* A sample that ends or is cut off stops wherever its wave happens to be, and
 * the next one starts from another level: both click. So every sample is taken
 * relative to the level it starts from, and what it leaves behind fades out. */
#define FADE_CYCLES 3580      /* 2 ms */
static int dmc_base, dmc_ends, dmc_cuts;
static double dmc_rest, dmc_rest_at = -1e9;
static double level[STEMS], bin_sum[STEMS], bin_cycles, bin_end, bin_at;
static double pulse_mix[31], tnd_mix[203];

static void bin_out(const double *v);

static const u8 len_table[32] = { 10,254,20,2,40,4,80,6,160,8,60,10,14,12,26,14,12,16,24,18,48,20,96,22,192,24,72,26,16,28,32,30 };
static const u8 duty_table[4] = { 0x02, 0x06, 0x1E, 0xF9 };
static const u16 noise_rate[16] = { 4,8,16,32,64,96,128,160,202,254,380,508,762,1016,2034,4068 };

static int env_out(u8 constant, u8 vol, u8 env) { return constant ? vol : env; }

static int sweep_target(const Pulse *p)
{
    int d = p->period >> (p->sweep & 7);
    return (p->sweep & 8) ? p->period - d - (p->id == 0) : p->period + d;
}

static void remix(void)
{
    int i, t;
    for (i = 0; i < 2; i++) {
        int p = 0;
        if (pu[i].len && pu[i].period >= 8 && ((pu[i].sweep & 8) || sweep_target(&pu[i]) < 0x800) && ((duty_table[pu[i].duty] >> pu[i].step) & 1))
            p = env_out(pu[i].constant, pu[i].vol, pu[i].env);
        level[P1 + i] = pu[i].low ? 0 : pulse_mix[p];
        level[P1_LOW + i] = pu[i].low ? pulse_mix[p] : 0;
    }
    t = tri.step < 16 ? 15 - tri.step : tri.step - 16;
    level[TRI] = tnd_mix[3 * t];
    level[NOISE] = noi.len && !(noi.lfsr & 1) ? tnd_mix[2 * env_out(noi.constant, noi.vol, noi.env)] : 0;
    level[DMC] = tnd_mix[dmc.level] - tnd_mix[dmc_base];
}

static double dmc_fading(double t)
{
    double x = (t - dmc_rest_at) / FADE_CYCLES;
    return x >= 1 ? 0 : dmc_rest * (0.5 + 0.5 * cos(M_PI * x));
}

static void dmc_end(double t)
{
    if (dmc.level == dmc_base) return;
    dmc_rest = dmc_fading(t) + level[DMC];
    dmc_rest_at = t;
    dmc_base = dmc.level;
    level[DMC] = 0;
}

static void env_clock(u8 *start, u8 *env, u8 *div, u8 vol, u8 loop)
{
    if (*start) { *start = 0; *env = 15; *div = vol; }
    else if (*div) --*div;
    else { *div = vol; if (*env) --*env; else if (loop) *env = 15; }
}

static void quarter(void)
{
    int i;
    for (i = 0; i < 2; i++) env_clock(&pu[i].envstart, &pu[i].env, &pu[i].envdiv, pu[i].vol, pu[i].loop);
    env_clock(&noi.envstart, &noi.env, &noi.envdiv, noi.vol, noi.loop);
    if (tri.reload) tri.linear = tri.reg & 0x7F; else if (tri.linear) tri.linear--;
    if (!(tri.reg & 0x80)) tri.reload = 0;
}

static void half(void)
{
    int i;
    for (i = 0; i < 2; i++) {
        Pulse *p = &pu[i];
        if (p->len && !p->loop) p->len--;
        if (!p->swdiv && (p->sweep & 0x80) && (p->sweep & 7) && p->period >= 8) {
            int t = sweep_target(p);
            if (t < 0x800) p->period = t < 0 ? 0 : t;
        }
        if (!p->swdiv || p->swreload) { p->swdiv = (p->sweep >> 4) & 7; p->swreload = 0; } else p->swdiv--;
    }
    if (noi.len && !noi.loop) noi.len--;
    if (tri.len && !(tri.reg & 0x80)) tri.len--;
}

static const u16 fc_at[4] = { 7457, 14913, 22371, 29829 };

static void dmc_clock(void)
{
    if (!dmc.silent) {
        if (dmc.shift & 1) { if (dmc.level <= 125) dmc.level += 2; }
        else if (dmc.level >= 2) dmc.level -= 2;
        dmc.shift >>= 1;
    }
    if (--dmc.bits == 0) {
        dmc.bits = 8;
        dmc.silent = !dmc.have;
        if (dmc.have) { dmc.shift = dmc.buf; dmc.have = 0; }
    }
    if (!dmc.have && dmc.left) {
        dmc.buf = pmap[dmc.addr >> 13][dmc.addr & 0x1FFF];
        dmc.have = 1;
        dmc.addr = dmc.addr == 0xFFFF ? 0x8000 : dmc.addr + 1;
        if (--dmc.left == 0 && dmc.loop) { dmc.addr = dmc.reg_addr; dmc.left = dmc.reg_len; }
    }
}

/* Add the present level to the output up to time t. */
static void hold(s32 t)
{
    int i;
    while (t > bin_end) {
        for (i = 0; i < STEMS; i++) bin_sum[i] = (bin_sum[i] + level[i] * (bin_end - bin_at)) / bin_cycles;
        bin_sum[DMC] += dmc_fading(bin_end);
        bin_at = bin_end;
        bin_end += bin_cycles;
        bin_out(bin_sum);
        memset(bin_sum, 0, sizeof bin_sum);
    }
    for (i = 0; i < STEMS; i++) bin_sum[i] += level[i] * (t - bin_at);
    bin_at = t;
}

static void apu_run(s32 end)
{
    for (;;) {
        s32 t = fc_base + fc_at[fc_step];
        int i;
        for (i = 0; i < 2; i++) if (pu[i].next < t) t = pu[i].next;
        if (tri.next < t) t = tri.next;
        if (noi.next < t) t = noi.next;
        if (dmc.next < t) t = dmc.next;
        if (t >= end) break;
        hold(t);
        for (i = 0; i < 2; i++)
            if (pu[i].next == t) {
                /* very high or silent: only the phase matters, and not much */
                int idle = !pu[i].len || pu[i].period < 8;
                pu[i].step = (pu[i].step + 1) & 7;
                pu[i].next += (pu[i].period + 1) * 2 * (idle ? 9 : 1);
            }
        if (tri.next == t) {
            int run = tri.len && tri.linear && tri.period >= 2;
            if (run) tri.step = (tri.step + 1) & 31;
            tri.next += run ? tri.period + 1 : 32;
        }
        if (noi.next == t) {
            noi.lfsr = (noi.lfsr >> 1) | (((noi.lfsr ^ (noi.lfsr >> (noi.mode ? 6 : 1))) & 1) << 14);
            noi.next += noise_rate[noi.rate] * (noi.len ? 1 : 16);
        }
        if (dmc.next == t) {
            int was = dmc.silent;
            dmc_clock();
            dmc.next += dmc_rate[dmc.rate];
            if (dmc.silent && !was) { remix(); dmc_end(t); dmc_ends++; }
        }
        if (fc_base + fc_at[fc_step] == t) {
            quarter();
            if (fc_step & 1) half();
            if (++fc_step == 4) { fc_step = 0; fc_base += 29830; }
        }
        remix();
    }
    hold(end);
}

static void apu_write(u32 a, u32 d)
{
    Pulse *p = &pu[(a >> 2) & 1];
    s32 t = apu_now + clk / 3;
    if (!recording || a == 0x4014 || a == 0x4016) return;
    apu_run(t);
    switch (a) {
    case 0x4000: case 0x4004: p->duty = d >> 6; p->loop = (d >> 5) & 1; p->constant = (d >> 4) & 1; p->vol = d & 15; break;
    case 0x4001: case 0x4005: p->sweep = d; p->swreload = 1; break;
    case 0x4002: case 0x4006: p->period = (p->period & 0x700) | d; break;
    case 0x4003: case 0x4007:
        p->period = (p->period & 0xFF) | ((d & 7) << 8);
        if (p->on) p->len = len_table[d >> 3];
        p->envstart = 1; p->step = 0;
        p->low = p->period > low_period;  /* decided once per note, so vibrato cannot move it */
        break;
    case 0x4008: tri.reg = d; break;
    case 0x400A: tri.period = (tri.period & 0x700) | d; break;
    case 0x400B: tri.period = (tri.period & 0xFF) | ((d & 7) << 8); if (tri.on) tri.len = len_table[d >> 3]; tri.reload = 1; break;
    case 0x400C: noi.loop = (d >> 5) & 1; noi.constant = (d >> 4) & 1; noi.vol = d & 15; break;
    case 0x400E: noi.mode = d >> 7; noi.rate = d & 15; break;
    case 0x400F: if (noi.on) noi.len = len_table[d >> 3]; noi.envstart = 1; break;
    case 0x4010: dmc.loop = (d >> 6) & 1; dmc.rate = d & 15; break;
    case 0x4011: dmc_end(t); dmc.level = dmc_base = d & 127; break;
    case 0x4012: dmc.reg_addr = 0xC000 + d * 64; break;
    case 0x4013: dmc.reg_len = d * 16 + 1; break;
    case 0x4015:
        pu[0].on = d & 1; pu[1].on = (d >> 1) & 1; tri.on = (d >> 2) & 1; noi.on = (d >> 3) & 1;
        if (!pu[0].on) pu[0].len = 0;
        if (!pu[1].on) pu[1].len = 0;
        if (!tri.on) tri.len = 0;
        if (!noi.on) noi.len = 0;
        if (!(d & 16)) {
            if (dmc.left) { dmc_end(t); dmc_cuts++; }
            dmc.left = dmc.have = 0; dmc.silent = 1;   /* not even the byte it was playing */
        }
        else if (!dmc.left) { dmc.addr = dmc.reg_addr; dmc.left = dmc.reg_len; }
        break;
    case 0x4017: fc_step = 0; fc_base = t; break;
    }
    remix();
}

static void apu_reset(double cycles_per_bin)
{
    int i;
    memset(pu, 0, sizeof pu); memset(&tri, 0, sizeof tri); memset(&noi, 0, sizeof noi); memset(&dmc, 0, sizeof dmc);
    pu[1].id = 1;
    noi.lfsr = 1; dmc.bits = 8; dmc.silent = 1;
    fc_step = 0; fc_base = 0;
    apu_now = 0;
    bin_cycles = cycles_per_bin; bin_end = cycles_per_bin; bin_at = 0;
    memset(bin_sum, 0, sizeof bin_sum);
    for (i = 1; i < 31; i++) pulse_mix[i] = 95.88 / (8128.0 / i + 100);
    for (i = 1; i < 203; i++) tnd_mix[i] = 163.67 / (24329.0 / i + 100);
    remix();
}

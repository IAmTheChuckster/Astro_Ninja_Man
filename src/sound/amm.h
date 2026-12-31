/* Encoder for the YMZ770's compressed format ("AMM"): MPEG-1 layer II style
 * subband coding, mono, 32 kHz, 1152 samples a frame, 30 bands. The header
 * bits and the end mark are the ones found in Cave's own sound ROMs. */

#define SLOT 32               /* samples per subband slot */
#define SLOTS 36              /* slots per full frame */
#define BANDS 30              /* 500 Hz each */
#define TOP_BAND 26           /* nothing above 13 kHz: the sounds have to fit in 8 MB */

/* First half of the standard's symmetric window, times 65536. */
static const s32 window_half[257] = {
    0, -1, -1, -1, -1, -1, -1, -2, -2, -2, -2, -3, -3, -4, -4, -5,
    -5, -6, -7, -7, -8, -9, -10, -11, -13, -14, -16, -17, -19, -21, -24, -26,
    -29, -31, -35, -38, -41, -45, -49, -53, -58, -63, -68, -73, -79, -85, -91, -97,
    -104, -111, -117, -125, -132, -139, -147, -154, -161, -169, -176, -183, -190, -196, -202, -208,
    -213, -218, -222, -225, -227, -228, -228, -227, -224, -221, -215, -208, -200, -189, -177, -163,
    -146, -127, -106, -83, -57, -29, 2, 36, 72, 111, 153, 197, 244, 294, 347, 401,
    459, 519, 581, 645, 711, 779, 848, 919, 991, 1064, 1137, 1210, 1283, 1356, 1428, 1498,
    1567, 1634, 1698, 1759, 1817, 1870, 1919, 1962, 2001, 2032, 2057, 2075, 2085, 2087, 2080, 2063,
    2037, 2000, 1952, 1893, 1822, 1739, 1644, 1535, 1414, 1280, 1131, 970, 794, 605, 402, 185,
    -45, -288, -545, -814, -1095, -1388, -1692, -2006, -2330, -2663, -3004, -3351, -3705, -4063, -4425, -4788,
    -5153, -5517, -5879, -6237, -6589, -6935, -7271, -7597, -7910, -8209, -8491, -8755, -8998, -9219, -9416, -9585,
    -9727, -9838, -9916, -9959, -9966, -9935, -9863, -9750, -9592, -9389, -9139, -8840, -8492, -8092, -7640, -7134,
    -6574, -5959, -5288, -4561, -3776, -2935, -2037, -1082, -70, 998, 2122, 3300, 4533, 5818, 7154, 8540,
    9975, 11455, 12980, 14548, 16155, 17799, 19478, 21189, 22929, 24694, 26482, 28289, 30112, 31947, 33791, 35640,
    37489, 39336, 41176, 43006, 44821, 46617, 48390, 50137, 51853, 53534, 55178, 56778, 58333, 59838, 61289, 62684,
    64019, 65290, 66494, 67629, 68692, 69679, 70590, 71420, 72169, 72835, 73415, 73908, 74313, 74630, 74856, 74992,
    75038,
};

/* Centre of each band on the ear's own scale (Bark). */
static const double bark[BANDS] = {
    2.45, 6.58, 9.79, 12.12, 13.87, 15.23, 16.32, 17.21, 17.96, 18.59, 19.13, 19.60, 20.02, 20.38, 20.70,
    20.99, 21.25, 21.49, 21.70, 21.90, 22.08, 22.24, 22.39, 22.53, 22.65, 22.77, 22.88, 22.98, 23.08, 23.17,
};

static double win[512], costab[32][32], scf[64];
static u8 *bits_out; static u32 bit_pos;

/* sin and cos without a maths library, so every build gives the same bytes */
static double sin_(double x)
{
    double r = x, t = x, k = 1;
    while (t > 1e-18 || t < -1e-18) { t = -t * x * x / ((k + 1) * (k + 2)); r += t; k += 2; }
    return r;
}
#define PI 3.14159265358979323846
static double cos_(double x)
{
    x -= 2 * PI * (s32)(x / (2 * PI));
    if (x > PI) x = 2 * PI - x;
    return x > PI / 2 ? -sin_(x - PI / 2) : sin_(PI / 2 - x);
}

static void amm_init(void)
{
    int i, k;
    for (i = 0; i < 512; i++) {
        win[i] = window_half[i <= 256 ? i : 512 - i] / (65536.0 * 32);
        if ((i >> 6) & 1) win[i] = -win[i];
    }
    for (k = 0; k < 32; k++)
        for (i = 0; i < 32; i++) costab[k][i] = cos_((2 * k + 1) * i * PI / 64);
    scf[0] = 2; scf[1] = 1.5874010519682; scf[2] = 1.25992104989487;
    for (i = 3; i < 63; i++) scf[i] = scf[i - 3] / 2;
}

/* Subbands of the 32 samples ending at x[31]; needs the 480 before them. */
static void analyse(const float *x, double *s)
{
    double y[64], z[32];
    int i, j, k;
    for (i = 0; i < 64; i++) {
        double t = 0;
        for (j = i; j < 512; j += 64) t += win[j] * x[31 - j];
        y[i] = t;
    }
    /* cos((2k+1)(i-16)) is even around i = 16 and odd around i = 48 */
    z[0] = y[16];
    for (i = 1; i <= 16; i++) z[i] = y[16 + i] + y[16 - i];
    for (i = 17; i < 32; i++) z[i] = y[16 + i] - y[80 - i];
    for (k = 0; k < 32; k++) {
        double t = 0;
        for (i = 0; i < 32; i++) t += z[i] * costab[k][i];
        s[k] = t;
    }
}

static void put(u32 v, int n)
{
    while (n--) {
        if ((v >> n) & 1) bits_out[bit_pos >> 3] |= 0x80 >> (bit_pos & 7);
        bit_pos++;
    }
}

/* Quantisers by band: how many, code width, and which entry of quant[]. */
static const struct { u16 levels; u8 bits, group; float snr; } quant[16] = {
    { 0, 0, 0, 0 }, { 3, 2, 5, 7 }, { 5, 3, 7, 11 }, { 7, 3, 0, 16 }, { 9, 4, 10, 20.84f }, { 15, 4, 0, 25.28f },
    { 31, 5, 0, 31.59f }, { 63, 6, 0, 37.75f }, { 127, 7, 0, 43.84f }, { 255, 8, 0, 49.89f }, { 511, 9, 0, 55.93f },
    { 1023, 10, 0, 61.96f }, { 2047, 11, 0, 67.98f }, { 4095, 12, 0, 74.01f }, { 8191, 13, 0, 80.03f }, { 16383, 14, 0, 86.05f },
};
static const u8 alloc_mid[8] = { 0, 1, 2, 4, 5, 6, 7, 8 };
static int alloc_bits(int b) { return b < 4 ? 4 : b < 11 ? 3 : 2; }
static int alloc_quant(int b, int a) { return b < 4 ? a : alloc_mid[a]; }
static int triplet_bits(int q) { return quant[q].group ? quant[q].group : quant[q].bits * 3; }

/* Scalefactors are 2 dB apart. */
static int scf_index(double peak)
{
    int i = 62;
    while (i > 0 && scf[i] < peak) i--;
    return i;
}

/* One frame of n slots (1-36). budget is in bits. */
static void frame(double (*s)[32], int n, int budget)
{
    int sf[3][BANDS], sel[BANDS], a[BANDS], b, g, i, used = 32, triplets = (n + 2) / 3;
    double need[BANDS], db[BANDS];

    for (b = 0; b < BANDS; b++) {
        int top = 62;
        for (g = 0; g < 3; g++) {
            double peak = 0;
            for (i = g * 12; i < g * 12 + 12 && i < n; i++) { double v = s[i][b] < 0 ? -s[i][b] : s[i][b]; if (v > peak) peak = v; }
            sf[g][b] = scf_index(peak);
            if (sf[g][b] < top) top = sf[g][b];
        }
        for (g = 1; g < 3; g++) if (g * 12 >= n) sf[g][b] = sf[g - 1][b];
        /* a step of one or two is not worth sending */
        for (g = 0; g < 2; g++) {
            int d = sf[g][b] - sf[g + 1][b];
            if (d >= -2 && d <= 2) sf[g][b] = sf[g + 1][b] = d < 0 ? sf[g][b] : sf[g + 1][b];
        }
        if (sf[0][b] > sf[1][b] && sf[0][b] - sf[1][b] <= 2) sf[0][b] = sf[1][b];
        sel[b] = sf[0][b] == sf[1][b] ? (sf[1][b] == sf[2][b] ? 2 : 1) : sf[1][b] == sf[2][b] ? 3 : 0;
        db[b] = 6 - top * 2.0;                /* loudest part of the band */
        a[b] = 0;
        used += alloc_bits(b);
    }
    /* How far noise must stay below each band, given what its neighbours hide. */
    for (b = 0; b < BANDS; b++) {
        double hide = -84;                    /* inaudible anyway */
        for (i = 0; i < BANDS; i++) {
            /* a clear tone hides less than the dense harmonics and noise higher up */
            double m = db[i] - (i < 2 ? 22 : i < 4 ? 16 : i > 14 ? 3 : 16 - 1.3 * (i - 4))
                - (i < b ? (bark[b] - bark[i]) * 11.0 : (bark[i] - bark[b]) * 30.0);
            if (m > hide) hide = m;
        }
        need[b] = db[b] - hide;
    }
    for (;;) {
        int best = -1, cost = 0;
        double worst = 0;                     /* stop when noise is hidden */
        for (b = 0; b < BANDS; b++) {
            double nmr = need[b] - quant[alloc_quant(b, a[b])].snr;
            int c;
            if (b >= TOP_BAND || a[b] + 1 >= 1 << alloc_bits(b) || (!a[b] && need[b] <= 0)) continue;
            if (nmr <= worst) continue;
            c = (triplet_bits(alloc_quant(b, a[b] + 1)) - triplet_bits(alloc_quant(b, a[b]))) * triplets;
            if (!a[b]) c += 2 + 6 * (sel[b] == 2 ? 1 : sel[b] ? 2 : 3);
            if (used + c > budget) continue;
            best = b; worst = nmr; cost = c;
        }
        if (best < 0) break;
        a[best]++;
        used += cost;
    }

    /* sync, full rate family, variable rate, whole packets, 32 kHz, rest, mono, table 4 */
    put(0xFFF, 12); put(6, 3); put(0, 1); put(n / 3, 4); put(2, 2); put(n % 3, 2); put(3, 2); put(0, 2); put(4, 3); put(0, 1);
    for (b = 0; b < BANDS; b++) put(a[b], alloc_bits(b));
    for (b = 0; b < BANDS; b++) if (a[b]) put(sel[b], 2);
    for (b = 0; b < BANDS; b++) if (a[b]) {
        put(sf[0][b], 6);
        if (sel[b] == 0) { put(sf[1][b], 6); put(sf[2][b], 6); }
        else if (sel[b] != 2) put(sf[2][b], 6);
    }
    for (i = 0; i < triplets; i++)
        for (b = 0; b < BANDS; b++) if (a[b]) {
            int q = alloc_quant(b, a[b]), j, c[3];
            double amp = scf[sf[i / 4][b]];
            for (j = 0; j < 3; j++) {
                double v = i * 3 + j < n ? s[i * 3 + j][b] / amp : 0;
                /* levels are 2/levels apart, centred on (levels-1)/2 */
                double r = (v * quant[q].levels + quant[q].levels) / 2;
                c[j] = r <= 0 ? 0 : (int)r;
                if (c[j] >= quant[q].levels) c[j] = quant[q].levels - 1;
            }
            if (quant[q].group) put(c[0] + quant[q].levels * (c[1] + quant[q].levels * c[2]), quant[q].group);
            else for (j = 0; j < 3; j++) put(c[j], quant[q].bits);
        }
    bit_pos = (bit_pos + 7) & ~7;
}

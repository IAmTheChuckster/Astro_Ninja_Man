/* brr: packs 16-bit samples into the Super Famicom's BRR format.
 * stdin: for each sound a 32-bit count (a multiple of 16), a 32-bit loop flag and the samples.
 * stdout: the blocks, 9 bytes for 16 samples. A looping sound repeats from its first block. */
#include <stdio.h>
#include <string.h>

static int clamp16(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

/* what the sound chip makes of a nibble; p1 and p2 are its last two outputs */
static int decode(int n, int shift, int filter, int p1, int p2)
{
    int s = (n * (1 << shift)) >> 1;
    p2 >>= 1;
    if (filter == 1) s += (p1 >> 1) + (-p1 >> 5);
    else if (filter == 2) s += p1 - p2 + (p2 >> 4) + ((p1 * -3) >> 6);
    else if (filter == 3) s += p1 - p2 + ((p1 * -13) >> 7) + ((p2 * 3) >> 4);
    return (short)(clamp16(s) * 2);
}

static double block(const short *x, int shift, int filter, int *p1, int *p2, unsigned char *nib)
{
    double sum = 0;
    int i, a = *p1, b = *p2;
    for (i = 0; i < 16; i++) {
        int rest = x[i] - decode(0, shift, filter, a, b), step = 1 << shift, k, best = 0, got = 0;
        int n = (rest + (rest < 0 ? -step / 2 : step / 2)) / step;
        double low = 1e30;
        for (k = n - 1; k <= n + 1; k++) {
            int c = k < -8 ? -8 : k > 7 ? 7 : k, v = decode(c, shift, filter, a, b);
            double e = (double)(v - x[i]) * (v - x[i]);
            if (e < low) { low = e; best = c; got = v; }
        }
        sum += low;
        nib[i] = best & 15;
        b = a; a = got;
    }
    *p1 = a; *p2 = b;
    return sum;
}

int main(void)
{
    static short x[1 << 20];
    int head[2], i, j;
    while (fread(head, 4, 2, stdin) == 2) {
        int n = head[0], p1 = 0, p2 = 0;
        if (n & 15 || n > 1 << 20 || fread(x, 2, n, stdin) != n) return 1;
        for (i = 0; i < n; i += 16) {
            unsigned char best[16] = { 0 }, nib[16], out[9];
            int f, s, bf = 0, bs = 0, b1 = 0, b2 = 0;
            double low = 1e30;
            for (f = 0; f < (i ? 4 : 1); f++)      /* the first block must not lean on earlier ones */
                for (s = 0; s <= 12; s++) {
                    int a = p1, b = p2;
                    double e = block(x + i, s, f, &a, &b, nib);
                    if (e < low) { low = e; bf = f; bs = s; b1 = a; b2 = b; memcpy(best, nib, 16); }
                }
            p1 = b1; p2 = b2;
            out[0] = bs << 4 | bf << 2 | (i + 16 == n ? head[1] ? 3 : 1 : 0);
            for (j = 0; j < 8; j++) out[1 + j] = best[2 * j] << 4 | best[2 * j + 1];
            fwrite(out, 1, 9, stdout);
        }
    }
    return 0;
}

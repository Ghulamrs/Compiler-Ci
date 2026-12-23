/* fast31xb: counted loops over arrays, which x86-64's -O2 takes four elements a turn (c90 after 1.30), at -O0, -O1
   and -O2 on both targets, as cl /Od prints it. Every length from 0 to 40, so each count of whole turns and each
   tail; starts that are not the array's own; ints, shorts, chars and their unsigned kinds; sums that wrap; shifts,
   products, comparisons, abs and small functions in the expression; a variable the loop does not change; float and
   double elements, never a floating sum; a bound that is a constant, a local, a parameter and a global; and the
   loops that must stay as written: an array read at another element than the one stored, a counter or a sum whose
   address is taken, a bound the body changes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define N 48
int a[N], b[N], c[N], d[N];
unsigned int ua[N], ub[N];
short sa[N], sb[N];
unsigned short wa[N];
signed char ca[N];
unsigned char ba[N];
float fa[N], fb[N], fc[N];
double da[N], db[N], dc[N];
int glimit = 37;
int gscale = -3;
float gf = 1.5f;
double gd = -0.75;

static void fill(void) {
    unsigned int r = 12345u; int i;
    for (i = 0; i < N; i++) {
        r = r * 1103515245u + 12345u;
        a[i] = (int)(r >> 3) - 0x0fffffff; b[i] = (int)((r >> 9) & 0xffff) - 30000; c[i] = 0; d[i] = i * 7 - 100;
        ua[i] = r; ub[i] = r >> 5;
        sa[i] = (short)(r >> 16); sb[i] = (short)(r >> 7); wa[i] = (unsigned short)(r >> 11);
        ca[i] = (signed char)(r >> 13); ba[i] = (unsigned char)(r >> 19);
        fa[i] = (float)((int)((r >> 8) & 1023) - 512) / 16.0f; fb[i] = (float)((int)((r >> 4) & 511) - 100) / 32.0f; fc[i] = 0;
        da[i] = (double)((int)((r >> 6) & 4095) - 2048) / 64.0; db[i] = (double)((int)((r >> 2) & 255) - 77) / 8.0; dc[i] = 0;
    }
    a[5] = 0x7fffffff; b[5] = -0x7fffffff - 1; a[6] = -0x7fffffff - 1; b[6] = 1; a[7] = 0; b[7] = 0;
    fa[9] = 0.0f; fb[9] = -0.0f; da[9] = -0.0; db[9] = 0.0;
}
static unsigned int sumi(const int *p) { unsigned int s = 0; int i; for (i = 0; i < N; i++) s = s * 31u + (unsigned int)p[i]; return s; }
static unsigned int sumf(const float *p) { unsigned int s = 0, u; int i; for (i = 0; i < N; i++) { memcpy(&u, &p[i], 4); s = s * 31u + u; } return s; }
static unsigned int sumd(const double *p) { unsigned int s = 0, u[2]; int i; for (i = 0; i < N; i++) { memcpy(u, &p[i], 8); s = s * 31u + u[0]; s = s * 31u + u[1]; } return s; }

static int least(int x, int y) { return x < y ? x : y; }
static int most(int x, int y) { return x > y ? x : y; }
static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int blend(int x, int y) { return (x & 0xff00) | (y >> 3) ^ (x + y); }
static float lerp(float x, float y) { return x * 0.75f + y * 0.25f; }
static double mixd(double x, double y) { return (x - y) * 0.5 + x / 3.0; }

/* sums of whole numbers, to every length */
static unsigned int sums(int n) {
    int i, s0 = 0, s2 = 0, s4 = 7; unsigned int s1 = 0, s3 = 0, s5 = 0, s6 = 0, s7 = 0, s8 = 0;
    for (i = 0; i < n; i++) s0 += a[i];
    for (i = 0; i < n; i++) s1 += (unsigned int)abs(a[i] - b[i]);
    for (i = 0; i < n; i++) s2 += sa[i] * sb[i] >> 4;
    for (i = 1; i < n; i++) s3 += (unsigned int)(clamp(b[i], -1000, 20000) + least(a[i], b[i]) - most(a[i - 1], b[i]));
    for (i = 0; i <= n; i++) s4 = s4 + (a[i] * b[i] ^ d[i]);
    for (i = 2; i < n; ++i) s5 += ua[i] >> 3 ^ ub[i - 2] << 2;
    for (i = 0; i < n; i += 1) s6 += (unsigned int)(wa[i] + ca[i] * 3 - ba[i + 1]);
    for (i = 0; i < n; i++) s7 += (unsigned int)(a[i] == b[i] ? d[i] : a[i] != 0 ? -d[i] : 5);
    for (i = 0; i < n; i++) s8 += (unsigned int)blend(a[i], d[i]) + (unsigned int)(sa[i] >> 2) + (wa[i] >> 2) + (unsigned int)(a[i] * gscale);
    return (unsigned int)s0 + s1 * 3u + (unsigned int)s2 * 5u + s3 * 7u + (unsigned int)s4 * 11u + s5 * 13u + s6 * 17u + s7 * 19u + s8 * 23u;
}

/* stores of one element, to every length; k is a variable the loops leave alone */
static unsigned int stores(int n, int k, float fk, double dk) {
    int i; unsigned int r;
    for (i = 0; i < n; i++) c[i] = a[i] + b[i] * k;
    for (i = 0; i < n; i++) c[i] = c[i] - (d[i] << 2);
    for (i = 1; i < n; i++) c[i - 1] = c[i - 1] ^ a[i] >> 5;
    for (i = 0; i < n; i++) c[i + 3] += sa[i] - (b[i] > 0 ? b[i] : -b[i]);
    for (i = 0; i < n; i++) ub[i] = (ua[i] >> 7) + (unsigned int)most(a[i], k) * 3u;
    r = sumi(c) + sumi((const int *)ub) * 3u;
    for (i = 0; i < n; i++) fc[i] = fa[i] * 0.5f + fb[i];
    for (i = 0; i < n; i++) fc[i] = -fc[i] / (fb[i] - fk + 0.015625f) + lerp(fa[i], gf);
    for (i = 3; i < n; i++) fb[i - 3] = fb[i - 3] * fk - fa[i] * 2;
    r = r * 7u + sumf(fc) + sumf(fb) * 3u;
    for (i = 0; i < n; i++) dc[i] = da[i] * db[i] - dk;
    for (i = 0; i <= n; i++) dc[i] = mixd(dc[i], da[i + 1]) + gd / (db[i] + 1000) - -da[i];
    return r * 7u + sumd(dc);
}

/* a bound in a global, and a counter that starts where the last loop left it */
static unsigned int bounds(void) {
    int i, s = 0, t = 0;
    for (i = 0; i < glimit; i++) s += d[i] * 3;
    for (i = 0; i < 9; i++) t += a[i] & 0xff;
    for (; i < 31; i++) t += b[i] & 0xff;
    for (i = 30; i < 27; i++) t += 1000000;
    for (i = -2; i < 3; i++) t += d[i + 2];
    return (unsigned int)s * 3u + (unsigned int)t + (unsigned int)i;
}

/* loops that must run as they are written */
static void bump(int *p) { *p += 1; }
static unsigned int as_written(int n) {
    int i, j, s = 0, t = 0, m = n; unsigned int r;
    for (i = 1; i < n; i++) c[i] = c[i - 1] + a[i];             /* each turn reads the last one's store */
    for (i = 0; i < n; i++) c[i] = c[i + 1] ^ b[i];             /* reads ahead of its own store */
    for (i = 0; i + 1 < n; i++) d[i + 1] = d[i] * 3 + 1;
    r = sumi(c) + sumi(d);
    for (j = 0; j < n; j++) { s += a[j]; bump(&s); }            /* two statements, and s reached by address */
    for (i = 0; i < m; i++) { t += b[i]; if (t & 1) m--; }      /* the bound changes */
    for (i = 0; i < n; i++) t += i * a[i];                      /* the counter as a value */
    for (i = 0; i < n; i += 2) t += a[i];                       /* a step of two */
    for (i = n - 1; i >= 0; i--) t += b[i] >> 1;                /* downwards */
    for (i = 0; i < n; i++) t += a[i] / 3 + (int)(ua[i] % 5u);  /* division */
    for (i = 0; i < n; i++) sa[i] = (short)(sa[i] + sb[i]);     /* a store narrower than the lanes */
    for (i = 0; i < n; i++) fc[i] = (float)(fa[i] * 0.5 + fb[i]);   /* worked out in double */
    return r + (unsigned int)s * 3u + (unsigned int)t * 5u + (unsigned int)m + sumf(fc) + (unsigned int)sa[3] + (unsigned int)sa[n > 0 ? n - 1 : 0];
}
/* a floating sum is added in the order written */
static double float_sums(int n) {
    int i; float s = 0; double t = 0;
    for (i = 0; i < n; i++) s += fa[i] * fb[i];
    for (i = 0; i < n; i++) t += da[i] * db[i];
    return (double)s + t;
}

int main(void) {
    int n; unsigned int all = 0, one;
    for (n = 0; n <= 40; n++) {
        fill();
        one = sums(n);
        one = one * 31u + stores(n, n - 20, (float)n * 0.25f - 3, (double)n / 7.0);
        one = one * 31u + as_written(n);
        one = one * 31u + (unsigned int)(int)(float_sums(n) * 16.0);
        if (n < 6 || n % 9 == 0 || n == 40) printf("n %d: %u\n", n, one);
        all = all * 33u + one;
    }
    fill();
    printf("bounds %u\n", bounds());
    printf("all %u\n", all);
    return 0;
}

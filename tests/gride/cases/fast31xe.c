/* hard.c - what the x86-64 lane's faster code must not get wrong: loops several elements a turn where the
   elements depend on each other, loops written out, floats in registers round longjmp and calls, repeats dropped
   across a store, values waiting in registers across calls and divisions, extensions dropped */
#include <stdio.h>
#include <string.h>
#include <setjmp.h>
#include <math.h>

#define N 37
#define M (N + 8)
int a[M], b[M], c[M];
unsigned ua[M], ub[M], uc[M];
short sa[M], sb[M];
unsigned char ca[M];
signed char sc[M];
float fa[M], fb[M], fc[M], fd[M];
double da[M], db[M];
long long la[M];
union { int w[M]; struct { int pad; int v[M - 1]; } s; } u;
int *gp;
int n, calls, gi;

static unsigned mix(unsigned h, unsigned v) { return (h ^ v) * 16777619u + (h >> 13); }
static unsigned fbits(float f) { unsigned v; memcpy(&v, &f, sizeof v); return v; }
static unsigned dbits(double d) { unsigned v[2]; memcpy(v, &d, sizeof d); return v[0] ^ (v[1] * 31u); }
static unsigned hashi(const int *p, int k) { unsigned h = 2166136261u; int i; for (i = 0; i < k; i++) h = mix(h, (unsigned)p[i]); return h; }
static unsigned hashf(const float *p, int k) { unsigned h = 2166136261u; int i; for (i = 0; i < k; i++) h = mix(h, fbits(p[i])); return h; }
static unsigned hashd(const double *p, int k) { unsigned h = 2166136261u; int i; for (i = 0; i < k; i++) h = mix(h, dbits(p[i])); return h; }
static int vol(int x) { volatile int v = x; return v; }

static void fill(void) {
    int i; unsigned s = 12345u;
    for (i = 0; i < M; i++) {
        s = s * 1103515245u + 12345u;
        a[i] = (int)(s >> 10) - 0x200000; b[i] = (int)((s >> 4) & 0xffff) - 30000; c[i] = i * 7 - 100;
        ua[i] = s; ub[i] = s ^ 0x80000000u; uc[i] = ~s >> (i & 7);
        sa[i] = (short)(s >> 3); sb[i] = (short)(s >> 11);
        ca[i] = (unsigned char)(s >> 5); sc[i] = (signed char)(s >> 9);
        fa[i] = (float)((int)(s >> 20) - 2048) * 0.25f; fb[i] = (float)(i - 20) * 0.5f + 0.25f; fc[i] = 0.0f;
        fd[i] = 1.0f / (float)(i + 3);
        da[i] = (double)((int)(s >> 12) - 500000) * 0.125; db[i] = 0.0;
        la[i] = (long long)a[i] * 65537;
        u.w[i] = i * 3 + 1;
    }
}

static int twice(int x) { return x + x; }
static int peek(int x) { return x + c[0]; }
static int count(int x) { return x + calls++; }
static int clampi(int x) { return x < 0 ? 0 : x > 255 ? 255 : x; }
static float scalef(float x) { return x * 0.75f + 1.0f; }

/* each loop in a function of its own: i its only other local */
#define LOOP(name, init, cond, step, stmt) static int name(void) { int i; for (init; cond; step) stmt; return i; }
#define SUM(name, T, start, expr) static T name(void) { int i; T s = start; for (i = 0; i < n; i++) s += expr; return s; }
#define SUMK(name, T, start, K, expr) static T name(void) { int i; T s = start; for (i = 0; i < K; i++) s += expr; return s; }
LOOP(l01, i = 0, i < n, i++, c[i] = a[i] + b[i] * 3)
LOOP(l02, i = 0, i < n, i++, c[i] = a[i] > b[i] ? a[i] - b[i] : b[i] - a[i])
LOOP(l03, i = 0, i < n, i++, uc[i] = ua[i] > ub[i] ? ua[i] - ub[i] : ub[i] - ua[i])
LOOP(l04, i = 0, i < n, i++, uc[i] = ua[i] * ub[i])
LOOP(l05, i = 0, i < n, i++, c[i] = a[i] >> 3)
LOOP(l06, i = 0, i < n, i++, uc[i] = (ua[i] >> 3) + (ub[i] << 5))
LOOP(l07, i = 0, i < n, i++, c[i] = a[i] / 8 + b[i] % 8)
LOOP(l08, i = 0, i < n, i++, c[i] = sa[i] * sb[i])
LOOP(l09, i = 0, i < n, i++, c[i] = clampi(b[i] >> 6) + twice(a[i]))
LOOP(l10, i = 0, i < n, i++, fc[i] = fa[i] * fb[i] + fa[i])
LOOP(l11, i = 0, i < n, i++, fc[i] = fa[i] / fb[i] - fd[i])
LOOP(l12, i = 0, i < n, i++, db[i] = da[i] * 0.5 + da[i])
LOOP(l13, i = 0, i < n, i++, db[i] = fa[i])
LOOP(l14, i = 0, i < n, i++, a[i] = a[i] + a[i])
LOOP(l15, i = 1, i < n, i++, a[i] = a[i - 1] + 1)
LOOP(l16, i = 0, i < n, i++, a[i] = a[i + 1])
LOOP(l17, i = 0, i < n, i++, a[i + 1] = a[i])
LOOP(l18, i = 0, i < n, i++, a[i] = b[i] + a[0])
LOOP(l19, i = 0, i < n, i++, a[i] = b[i] + a[n - 1])
LOOP(l20, i = 0, i < n, i++, a[i + 4] = a[i] ^ b[i])
LOOP(l21, i = 0, i < n, i++, fc[i + 1] = fc[i] * 0.5f)
LOOP(l22, i = 0, i < n, i++, u.w[i] = u.s.v[i])
LOOP(l23, i = 0, i < n, i++, u.s.v[i] = u.w[i])
LOOP(l24, i = 0, i < n, i++, u.s.v[i] = u.w[i] + b[i])
LOOP(l25, i = 0, i < n, i++, gp[i] = a[i])
LOOP(l26, i = 0, i < n, i++, a[i] = gp[i] + 1)
LOOP(l27, i = 0, i < n, i++, c[i] = a[i] + *gp)
LOOP(l28, i = 0, i < n, i++, c[i] = peek(b[i]))
LOOP(l29, i = 0, i < n, i++, c[i] = count(a[i]))
LOOP(l30, i = 0, i < n, i++, c[i] = i * i - n)
LOOP(l31, i = 3, i <= n, i++, c[i] = a[i] - i)
LOOP(l32, i = n - 1, i >= 0, i--, c[i] = b[i] + i)
LOOP(l33, i = 0, i != n, i++, c[i] = a[i] & b[i])
LOOP(l34, i = 0, i < n, i += 2, c[i] = a[i] | 1)
LOOP(l35, i = 0, i < n, i++, c[i] = n--)
LOOP(l36, i = 0, i < n, i++, n = a[i] & 15)
LOOP(l37, i = 0, i < n, i++, a[i] = c[i] + n)
LOOP(l38, i = 0, i < n, i++, fc[i] = scalef(fa[i]))
LOOP(l39, i = 0, i < n, i++, fc[i] = fa[i] > fb[i] ? fa[i] : fb[i])
LOOP(l40, i = 0, i < n, i++, fc[i] = -fa[i] + (float)i)
LOOP(l41, i = 0, i < n, i++, c[i] = (int)fa[i])
LOOP(l42, i = 0, i < n, i++, fc[i] = (float)a[i])
LOOP(l43, i = 0, i < n, i++, c[i] = ca[i] + sc[i])
LOOP(l44, i = 0, i < n, i++, c[i] = -a[i] + ~b[i])
LOOP(l45, i = 0, i < n, i++, c[i] = a[i] << (i & 7))
LOOP(l46, i = 0, i < n, i++, c[i] = a[i] == b[i] || a[i] < 0)
LOOP(l47, i = 0, i < n, i++, uc[i] = ua[i] / 16 + ub[i] % 32)
LOOP(l48, i = 0, i < n, i++, c[i + 2] = a[i + 1] - b[i + 3])
LOOP(l49, i = 2, i < n, i++, c[i - 2] = a[i - 1] - b[i])
LOOP(l50, i = 0, i < 37, i++, c[i] = a[i] - b[i])
LOOP(l51, i = 0, i <= 6, i++, c[i] = a[i] * 5)
LOOP(l52, i = 0, i < n, i++, la[i] = la[i] + a[i])
LOOP(l53, i = 0, i < n, i++, uc[i] = ua[i] * ub[i] - (ua[i] * 3))
SUM(s01, unsigned, 0, sa[i] * sb[i])
SUM(s02, unsigned, 0, ca[i])
SUM(s03, unsigned, 7, sc[i])
SUM(s04, unsigned, 0, ua[i] ^ ub[i])
SUM(s05, unsigned, 0, i)
SUM(s06, short, 0, sa[i])
SUM(s07, long long, 0, a[i])
SUM(s08, long long, 0, ua[i])
SUM(s09, long long, 0, la[i])
SUM(s10, float, 0.0f, fd[i])
SUM(s11, float, 0.5f, fd[i] * fa[i])
SUM(s12, double, 0.0, fd[i])
SUM(s13, int, -5, b[i] >> 2)
SUM(s14, int, 0, a[i] > b[i] ? 1 : -1)
SUM(s15, unsigned, 0, ua[i] * ub[i])
SUM(s16, int, 0, sa[i] - sc[i])
SUM(s17, unsigned, 0, ua[i] > ub[i])
SUM(s18, int, 0, a[i] - s)
SUMK(s19, unsigned, 3, 37, ua[i] + sa[i])
SUMK(s20, int, 0, 13, b[i] * c[i])
static unsigned ghash(void) { return mix(mix(mix(mix(hashi(a, M), hashi(c, M)), hashi((int *)uc, M)), mix(hashf(fc, M), hashd(db, M))), mix(mix(hashi(u.w, M), hashi((int *)la, 2 * M)), (unsigned)n * 7u + (unsigned)calls)); }

static unsigned t_vec(void) {
    static int (*const loops[])(void) = { l01, l02, l03, l04, l05, l06, l07, l08, l09, l10, l11, l12, l13, l14, l15, l16, l17, l18, l19, l20, l21, l22, l23, l24,
        l25, l26, l27, l28, l29, l30, l31, l32, l33, l34, l35, l36, l37, l38, l39, l40, l41, l42, l43, l44, l45, l46, l47, l48, l49, l50, l51, l52, l53 };
    int k, j; unsigned h = 0; long long ls;
    for (k = 0; k <= N; k += (k < 10 ? 1 : 9)) {
        for (j = 0; j < (int)(sizeof loops / sizeof *loops); j++) {
            n = k; fill(); gp = j == 24 ? a + 1 : j == 25 ? a + 2 : &n;
            h = mix(h, (unsigned)loops[j]()); h = mix(h, ghash());
        }
        n = k; fill();
        h = mix(h, s01()); h = mix(h, s02()); h = mix(h, s03()); h = mix(h, s04()); h = mix(h, s05()); h = mix(h, (unsigned)s06());
        ls = s07(); h = mix(h, (unsigned)ls); h = mix(h, (unsigned)(ls >> 32)); ls = s08(); h = mix(h, (unsigned)ls); h = mix(h, (unsigned)(ls >> 32));
        ls = s09(); h = mix(h, (unsigned)ls); h = mix(h, (unsigned)(ls >> 32));
        h = mix(h, fbits(s10())); h = mix(h, fbits(s11())); h = mix(h, dbits(s12())); h = mix(h, (unsigned)s13()); h = mix(h, (unsigned)s14());
        h = mix(h, s15()); h = mix(h, (unsigned)s16()); h = mix(h, s17()); h = mix(h, (unsigned)s18()); h = mix(h, s19()); h = mix(h, (unsigned)s20());
    }
    return h;
}

int main(void) {
    printf("vec   %08x\n", t_vec());
    return 0;
}

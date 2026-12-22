/* What -O2 walks in place of a call, in every place a call may stand: in another's arguments, a loop's three parts, a
   condition, a switch, ?:, an index, a struct's member, beside a call with stack arguments, twice in one expression, and
   with abs, fabs and sqrt as instructions among them. -O0, -O1 and -O2 print what cl prints. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
typedef struct { double d; float f; short s; signed char c; } Mix;
static int calls;
static int add(int a, int b) { return a + b; }
static int six(int a, short b, signed char c, unsigned char d, long long e, unsigned f) { return (int)(a - b * 2 + c * 3 - d + e * 5 + f); }
static double mixd(float a, double b, int c) { return a * c - b; }
static float halve(float v) { return v / 2; }
static int kind(int k) { switch (k & 3) { case 0: return 7; case 1: k += 5; case 2: return k; default: break; } return -k; }
static unsigned char low(int v) { return (unsigned char)v; }
static short cutdown(int v) { return (short)v; }
static int sum(const int *p, int n) { int s = 0; while (n-- > 0) { if (*p == 4) { p++; continue; } s += *p++; } return s; }
static void bump(int *p) { *p += 3; if (*p > 40) return; *p += 1; }
static int nothing(void) { calls++; return calls; }
static double many(double a, int b, double c, int d, double e, int f, double g) { return a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 + g * 7; }
static Mix build(int k, double v) { Mix m; m.d = mixd(halve((float)v), sqrt(v), add(k, 1)); m.f = halve((float)k); m.s = cutdown(70000 + kind(k)); m.c = (signed char)low(300 + k); return m; }
int main(void) {
    int a[6] = { 1, 2, 3, 4, 5, 6 }, i, j, t = 0; double d = 2.25; Mix m;
    for (i = add(0, 0); add(i, 1) < 7; i = add(i, 1)) t += a[add(i, 0)] * kind(i) + kind(kind(i));
    printf("%d\n", t);
    printf("%d %d\n", six(add(1, 2), cutdown(65537), (signed char)low(255), low(511), 1LL << 20, 9u), add(add(1, 2), add(3, add(4, 5))));
    printf("%.3f %.3f\n", mixd(halve(3.0f), fabs(-d) * sqrt(d), abs(-4)), halve(halve(5.0f)) + mixd(1.5f, d, 2) * mixd(2.5f, -d, 3));
    printf("%.2f\n", many(halve(1.0f), add(1, 1), fabs(d - 9), kind(3), sqrt(16.0), abs(kind(7)), mixd(1.0f, 2.0, 3)));
    for (i = 0; i < 5; i++) { m = build(i, d + i); printf("%.4f %.2f %d %d\n", m.d, m.f, m.s, m.c); }
    for (i = 0; i < 4; i++) bump(&a[i + 1]);
    j = 38; bump(&j); printf("%d %d %d\n", sum(a, 6), j, build(add(1, 1), 4.0).s);
    switch (kind(add(2, 4))) { case 6: printf("six\n"); break; default: printf("not six\n"); }
    printf("%d %d\n", kind(2) > kind(3) && add(1, -1) ? add(5, 5) : low(kind(8) + 256), !add(2, -2) || nothing() > 100);
    i = nothing(); j = nothing(); do { t = add(t, -100); } while (t > add(-500, 0)); printf("%d %d %d %d\n", i, j, calls, t);
    return 0;
}

/* c90 1.31, the C6747 at -O1 and -O2: doubles and long longs in register pairs, floats in registers, across calls,
   as parameters in every place, stepped, compared, shifted, converted; beside locals whose address is taken, a
   function that calls setjmp, a variadic one, and more such locals than there are pairs. As cl /Od prints it. */
#include <stdio.h>
#include <string.h>
#include <setjmp.h>
#include <stdarg.h>
#include <math.h>

static void show(const char *what, double d) { union { double d; unsigned u[2]; } v; v.d = d; printf("%s %08x%08x\n", what, v.u[1], v.u[0]); }
static void showf(const char *what, float f) { union { float f; unsigned u; } v; v.f = f; printf("%s %08x\n", what, v.u); }
static void showl(const char *what, long long x) { printf("%s %08x%08x\n", what, (unsigned)((unsigned long long)x >> 32), (unsigned)x); }

static double half(double x) { return x * 0.5; }
static double mix(int a, double b, int c, double d, float e, double f, int g, double h, long long i, double j) {
    double s = b + d * 2.0 + f * 3.0 + h * 4.0 + j * 5.0;
    long long t = i + a + c + g;
    s += (double)e; s += (double)t;
    return s;
}
static long long widen(int a, long long b, long long c, int d, long long e) {
    long long x = b, y = c, z = e; int k;
    for (k = 0; k < a; k++) { x += y; y ^= z; z++; x--; }
    if (x > y) x -= d; else y -= d;
    return x * 3 + y - (z << 2) + (x >> 5);
}
/* doubles held across calls */
static double across(double a, double b, int n) {
    double s = a, p = b, q = 0.0; int i;
    for (i = 0; i < n; i++) { s = s + half(p); p = p * 1.25 - half(s); q += s - p; }
    return s + p * 2.0 + q;
}
/* more doubles than register pairs, in a function that calls nothing */
static double many(double x) {
    double a = x, b = x + 1.0, c = x + 2.0, d = x + 3.0, e = x + 4.0, f = x + 5.0, g = x + 6.0, h = x + 7.0;
    double i = x + 8.0, j = x + 9.0, k = x + 10.0, l = x + 11.0, m = x + 12.0, n = x + 13.0; int t;
    for (t = 0; t < 5; t++) { a += b; b += c; c += d; d += e; e += f; f += g; g += h; h += i; i += j; j += k; k += l; l += m; m += n; n += a; }
    return a - b + c - d + e - f + g - h + i - j + k - l + m - n;
}
/* and in one that does call */
static double manyc(double x) {
    double a = x, b = x + 1.0, c = x + 2.0, d = x + 3.0, e = x + 4.0, f = x + 5.0; int t;
    for (t = 0; t < 4; t++) { a += half(b); b += half(c); c += half(d); d += half(e); e += half(f); f += half(a); }
    return a + b * 2.0 + c * 3.0 + d * 4.0 + e * 5.0 + f * 6.0;
}
static double steps(void) { double d = 1.5, e; long long n = 0x7ffffffeLL, m; float f = 2.5f, g;
    e = d++; e += d--; e += d; d--; d--; e += d;
    m = n++; m += n++; m += n--; n--; n--; n--; m ^= n;
    g = f++; g += f--; g += f;
    showl("steps.m", m); showl("steps.n", n); showf("steps.g", g);
    return e; }
static long long shifts(long long x, int k) { long long a = x << k, b = x >> k; unsigned long long u = (unsigned long long)x >> k;
    long long c = x << 3, d = x >> 33, e = x << 32; return a ^ b ^ (long long)u ^ c ^ d ^ e; }
static int compares(double a, double b, long long x, long long y, float f, float g) {
    int r = 0; double c = a; long long z = x; float h = f;
    if (c < b) r |= 1; if (c <= b) r |= 2; if (c > b) r |= 4; if (c >= b) r |= 8; if (c == b) r |= 16; if (c != b) r |= 32;
    if (z < y) r |= 64; if (z <= y) r |= 128; if (z > y) r |= 256; if (z >= y) r |= 512; if (z == y) r |= 1024; if (z != y) r |= 2048;
    if (h < g) r |= 4096; if (h >= g) r |= 8192; if (!c) r |= 16384; if (!z) r |= 32768; if (c && z) r |= 65536;
    return r; }
static double converts(int i, unsigned u, long long l, float f) { double d = i, e = u, g = (double)l, h = f; long long m = (long long)(d * 3.0); int k = (int)(h * 2.0);
    float q = (float)(e + g); unsigned w = (unsigned)(e - 5.0); return d + e + g + h + (double)m + k + (double)q + w; }
/* an address taken beside ones that are not */
static void bump(double *p, long long *q) { *p += 1.0; *q += 3; }
static double mixed(double a) { double kept = a, loose = a * 2.0; long long lk = 5, ll = 7; int i;
    for (i = 0; i < 3; i++) { bump(&loose, &ll); kept += loose; lk += ll; }
    return kept + (double)lk; }
static jmp_buf jb;
static double jumper(double a) { double d = a; long long n = 1; if (setjmp(jb)) return d + (double)n; d += 1.0; n += 2; if (a > 0.0) longjmp(jb, 1); return -1.0; }
static double sum(int n, ...) { va_list ap; double s = 0.0; int i; va_start(ap, n); for (i = 0; i < n; i++) { double d = va_arg(ap, double); s += d * (i + 1); } va_end(ap); return s; }
static double recur(int n, double acc) { double here = acc + n * 0.25; if (n == 0) return here; return recur(n - 1, here) + here; }
static long long lswitch(long long v) { long long r = 0; switch (v) { case 0: r = 1; break; case 0x100000000LL: r = 2; break; case -1: r = 3; break; default: r = v + 4; } return r; }
static float fl(float a, float b, int n) { float s = a, t = b; int i; for (i = 0; i < n; i++) { s = s * t + (float)i; t = t - 0.125f; if (s > 100.0f) s = s * 0.5f; } return s + t; }
static double cond(double a, double b, int c) { double x = c ? a : b, y = c > 1 ? x + a : x - b; return a < b ? x * y : y - x; }
double ga[8] = { 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0 }; long long gl[4] = { 1, -2, 0x123456789LL, -0x7fffffffffLL };
static double arrays(int n) { double s = 0.0, p = 1.0; long long t = 0; int i;
    for (i = 0; i < n; i++) { s += ga[i] * ga[7 - i]; p = p * 1.5 + ga[i]; t += gl[i & 3] * (i + 1); ga[i] = s - p; gl[i & 3] ^= t; }
    return s + p + (double)t; }

/* fabs is one instruction on the C6747: in a sum, of a difference, of a float widened, of a volatile, of minus zero, as an argument */
static double mags(const double *p, int n) { int i; double s = 0, d = 0; for (i = 0; i < n; i++) { s += fabs(p[i]) - fabs(p[i] - 1.0) * 0.5; d = fabs(d - p[i]); } return s + d; }
static double mag2(double a, float b) { volatile double v = a; double z = -0.0; return fabs(a) * 4.0 + fabs(b) + fabs(v) / 8.0 + 1.0 / (fabs(z) + fabs(fabs(a) - fabs((double)b)) + 2.0); }
int main(void) {
    int i;
    show("mix", mix(1, 2.0, 3, 4.0, 5.5f, 6.0, 7, 8.0, 9000000000LL, 10.0));
    showl("widen", widen(7, 0x123456789LL, -5, 9, 0xfffffffffLL)); showl("widen0", widen(0, 5, 9, 2, 1));
    show("across", across(1.0, 3.0, 9)); show("across0", across(1.0, 3.0, 0));
    show("many", many(0.5)); show("manyc", manyc(0.5)); show("steps", steps());
    for (i = 0; i < 64; i += 7) showl("shifts", shifts(0x8123456789abcdefLL, i));
    printf("compares %d %d %d %d\n", compares(1.0, 2.0, 5, 9, 1.0f, 2.0f), compares(2.0, 2.0, -9, -9, 3.0f, 3.0f), compares(0.0, -1.0, 0, -1, 4.0f, 1.0f), compares(-0.0, 0.0, 0x100000000LL, 1, 0.0f, -0.0f));
    show("converts", converts(-7, 4000000000u, -123456789012LL, 2.75f));
    show("mixed", mixed(1.5)); show("jumper", jumper(2.0)); show("jumper-", jumper(-2.0));
    show("sum", sum(4, 1.5, 2.5, -3.0, 4.25)); show("recur", recur(6, 1.0));
    showl("lswitch", lswitch(0)); showl("lswitch", lswitch(0x100000000LL)); showl("lswitch", lswitch(-1)); showl("lswitch", lswitch(77));
    showf("fl", fl(1.5f, 2.0f, 12)); showf("fl0", fl(1.5f, 2.0f, 0));
    show("cond", cond(1.0, 2.0, 0)); show("cond", cond(3.0, 2.0, 1)); show("cond", cond(3.0, 2.0, 2));
    show("arrays", arrays(8)); show("arrays", arrays(3)); show("ga", ga[5]); showl("gl", gl[2]);
    { static const double m[7] = { -1.5, 0.0, 2.25, -0.0, -1e300, 3e10, -0.125 };
      show("mags", mags(m, 7)); show("mags", mags(m, 0)); show("mag2", mag2(-3.5, -2.5f)); show("mag2", mag2(0.75, 9.0f)); }
    return 0;
}

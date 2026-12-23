/* What c90 1.31 changed for the C6747: a switch's arms and one-armed ifs under a test, doubles and long longs in
   register pairs, calls and returns, fabs, stepped pointers. Every line is as cl /Od prints it. */
#include <stdio.h>
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <string.h>

typedef unsigned long u32;
typedef unsigned long long u64;
typedef long long i64;

static u32 h;
static void mix(u32 v) { h = (h ^ v) * 16777619UL; h ^= h >> 13; }
static void mixd(double d) { u32 w[2]; memcpy(w, &d, 8); mix(w[0]); mix(w[1]); }
static void mixl(u64 v) { mix((u32)v); mix((u32)(v >> 32)); }
static void line(const char *name) { printf("%-6s %08lx\n", name, h); h = 0; }

/* ---- switch ---- */
static int sw1(int x) {
    int r = 0;
    switch (x) {
    case 0: r = 5; break;
    case 1: r = x + 7;
    case 2: r += 3; break;
    case -4: r = -x; break;
    case 100: r = 1; break;
    case 7: case 8: r = x * x; break;
    default: r = x ^ 0x55; break;
    }
    return r;
}
static int sw2(int x, int *p) {
    switch (x & 7) {
    case 0: *p += 1; break;
    case 1: *p -= 2; return 11;
    case 2: p[1] = p[0]; break;
    case 3: mix((u32)x); break;
    case 5: if (*p > 3) *p = 0; break;
    case 6: x = x * 3;
    case 7: *p ^= x; break;
    }
    return x;
}
static u32 sw3(const unsigned char *s, int n) {
    u32 a = 0; int i;
    for (i = 0; i < n; i++) {
        switch (s[i]) {
        case ' ': continue;
        case 'a': a += 1; break;
        case 'b': a += a; break;
        case 'c': if (a & 1) break; a += 3; break;
        case 'z': i = n; break;
        default: a ^= s[i]; break;
        }
        a = a * 31 + (u32)i;
    }
    return a;
}
static int sw4(unsigned x) {          /* no default, arms that return, a value past every arm */
    switch (x) { case 3: return 30; case 1: return 10; case 2: x += 5; break; case 0x80000000U: return -1; }
    return (int)(x & 0xff) + 1;
}

/* ---- if with no else ---- */
static int g1, g2;
static int ifa(int *p, int d, int n) {
    int q = -1;
    if (p) q = *p;
    if (d) q += n / d;
    if (d != 0 && n % d == 0) q++;
    if (q > 100) q = 100;
    if (q < -100) { q = -100; g1++; }
    if (p && *p > 5) g2 += *p;
    return q;
}
static u32 ifb(u32 x) {
    if (x & 1) x += 3;
    if (x & 2) x ^= 0x10;
    if (x > 20) x -= 20;
    if (!(x & 4)) x <<= 1;
    if (x == 0) x = 99;
    return x;
}
static int ifc(int a, int b) {
    int r = 0;
    if (a++ > b) r = a;
    if (--b == a) r += 7;
    if (a - b > 2) { r += a; a = b; }
    if (a == b) r ^= 0x40;
    return r + a - b;
}
static double ifd(double x, i64 k) {
    double r = 1.0;
    if (x < 0.0) x = -x;
    if (k < 0) k = -k;
    if (x > 2.0) r = x * 0.5;
    if (k > 5) { r += (double)k; k -= 5; }
    if (r != x) r -= 1.0;
    return r + (double)k;
}

/* ---- doubles and long longs ---- */
static double dd(double a, double b, int n) {
    double s = 0.0, t = a, u;
    int i;
    for (i = 0; i < n; i++) {
        u = t * b + s;
        s = s - u / (double)(i + 1);
        t = u - floor(u);
        if (s < 0.0) s = -s;
    }
    return s + t;
}
static u64 ll(u64 a, u64 b, int n) {
    u64 s = 0, c = a; i64 d = (i64)b; int i;
    for (i = 0; i < n; i++) {
        s += c * b;
        c = (c << 7) | (c >> 57);
        d = d / 3 - (i64)i;
        if (d < 0) d = -d + (i64)(s & 0xff);
        s ^= (u64)d >> (i & 31);
        if (c > s) c -= s;
    }
    return s + c + (u64)d;
}
static double conv(i64 a, double d, unsigned u, float f) {
    double r = (double)a + d;
    i64 k = (i64)(d * 1000.0);
    u64 w = (u64)u * (u64)u;
    float g = f * 3.0f + (float)u;
    r += (double)k + (double)(i64)(w >> 8) + (double)g;
    return r;
}
static double six(double a, double b, double c, i64 p, i64 q, double e) {   /* more pairs than there are */
    double x = a * b, y = b * c, z = c * a, w = a + b + c, v = e - a;
    i64 m = p * q, n = p - q, o = p + q + (i64)w;
    x = x + y * z - w / (v + 100.0);
    m = m + n * o;
    return x + y + z + w + v + (double)(m % 1000003) + (double)(n ^ o);
}

/* ---- calls and returns ---- */
static int leaf3(int a, int b, int c) { return a * b - c; }
static int many(int a, int b, int c, int d, int e, int f, int g, int h2, int i, int j, int k, int l) {
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h2 + 9 * i + 10 * j + 11 * k + 12 * l;
}
static double dleaf(double x, double y) { return x * y - x; }
static i64 lleaf(i64 x, int s) { return (i64)(((u64)x << s) - (u64)x); }
struct pt { int x, y; double w; };
static struct pt mk(int x, int y) { struct pt p; p.x = x; p.y = y; p.w = (double)x / 4.0; return p; }
static int callmix(int a, int b) {
    int r = leaf3(a, b, 1) + leaf3(b, a + 1, 2) * leaf3(a - 1, 3, b);
    double d = dleaf((double)a, 1.5) + dleaf(dleaf(2.0, (double)b), 0.25);
    i64 q = lleaf((i64)a * 1000003, b & 15) + lleaf(-(i64)b, 3);
    struct pt p = mk(a + b, a - b);
    r += many(a, b, r, a, b, r, 1, 2, 3, a, b, r);
    r += (int)d + (int)(q & 0xffff) + p.x * p.y + (int)(p.w * 8.0);
    return r;
}
static int ack(int m, int n) {
    if (m == 0) return n + 1;
    if (n == 0) return ack(m - 1, 1);
    return ack(m - 1, ack(m, n - 1));
}
static int isodd(unsigned n);
static int iseven(unsigned n) { if (n == 0) return 1; return isodd(n - 1); }
static int isodd(unsigned n) { if (n == 0) return 0; return iseven(n - 1); }
static int early(const int *p, int n) {
    int i;
    if (!p) return -1;
    if (n <= 0) return -2;
    for (i = 0; i < n; i++) if (p[i] < 0) return i;
    return n;
}
static int er(int a, int b) { if (a == b) return 0; return leaf3(a, b, a) + leaf3(b, a, b); }
static int vsum(int n, ...) { va_list ap; int s = 0; va_start(ap, n); while (n-- > 0) s += va_arg(ap, int); va_end(ap); return s; }
static double vsumd(int n, ...) { va_list ap; double s = 0.0; va_start(ap, n); while (n-- > 0) s += va_arg(ap, double); va_end(ap); return s; }
static int cnt;
static int bump(int k) { cnt += k; return cnt; }
static int order(void) {
    int a, b, c;
    cnt = 1; a = bump(2); b = bump(a); b += cnt; c = leaf3(cnt, b, a); c += bump(cnt);
    return a + b * 100 + c * 10000 + cnt;
}
static int loc(int a) { int t[6]; int *p = &a; int i; for (i = 0; i < 6; i++) t[i] = a * i; *p += t[5]; return a + t[2]; }
typedef int (*fn3)(int, int, int);
static int viaptr(fn3 f, int a) { return f(a, a + 1, f(a, 2, 3)) + f(1, a, 0); }

/* ---- fabs ---- */
static double fb(double x) { return fabs(x) + fabs(-x) * 2.0 - fabs(x - 10.0); }
static double (*fp)(double) = fabs;

/* ---- setjmp ---- */
static jmp_buf jb;
static void thrower(int k) { if (k > 2) longjmp(jb, k); }
static int sj(int n, int x) {
    volatile int i = 0; volatile double acc = 0.5; int r;
    r = setjmp(jb);
    if (r) { acc += (double)r; i++; }
    switch (x & 3) { case 0: acc += 1.0; break; case 1: acc -= 0.25; break; case 2: acc *= 1.5; break; }
    if (i < n) thrower(i + 3);
    return (int)(acc * 4.0) + i + leaf3(x, i, n);
}

/* ---- loops ---- */
static int gA[44]; static short gS[44]; static unsigned char gB[44]; static double gD[20]; static u32 gW[12], gV[12], gR[12];
static void step1(int n) { int i; for (i = 0; i < n; i++) gA[i + 1] = gA[i] + gS[i]; }
static void step2(int *p, int *q, int n) { int i; for (i = 0; i < n; i++) p[i] = (q[i] * 3 + q[i + 1]) & 0xffff; }
static int step3(int n) { int i, s = 0; for (i = n - 1; i >= 0; i--) { s += gA[i]; gA[i] = s; } return i; }
static u32 step4(int n) { u32 s = 0; int i; for (i = 0; i < n; i += 3) { s += gB[i]; gB[i] = (unsigned char)(s >> 1); if (s & 4) i--; } return s + (u32)i; }
static double step5(int n) { int i; double s = 0.0; for (i = 0; i < n; i++) { gD[i] = gD[i] * 0.5 + s; s += gD[i]; } return s; }
static void step6(unsigned char k) { unsigned char i; for (i = k; i != 5; i++) gB[i & 31] += i; }
static void alias(int *p, int n) { int i; for (i = 0; i < n; i++) { gA[i] += 1; *p += gA[i]; } }
static u32 wadd(u32 *r, const u32 *a, const u32 *b, int n) {
    u32 c = 0; int i;
    for (i = 0; i < n; i++) { u32 s = a[i] + c; c = s < c; s += b[i]; if (s < b[i]) c = 1; r[i] = s; }
    return c;
}
static u32 mulw(u32 *r, const u32 *a, u32 m, int n) {
    u32 c = 0; int i;
    for (i = 0; i < n; i++) { u64 t = (u64)a[i] * m + c; r[i] = (u32)t; c = (u32)(t >> 32); }
    return c;
}
static int minmax(const int *a, int n, int *lo, int *hi) {
    int i, mn = a[0], mx = a[0], k = 0;
    for (i = 1; i < n; i++) { if (a[i] < mn) { mn = a[i]; k = i; } if (a[i] > mx) mx = a[i]; }
    *lo = mn; *hi = mx; return k;
}
static int count(const unsigned char *s) { int n = 0; while (*s) { if (*s == 'a') n++; if (*s > 'm') n += 2; s++; } return n; }

static void fill(void) {
    int i; u32 x = 12345;
    for (i = 0; i < 44; i++) {
        x = x * 1103515245UL + 12345UL;
        gA[i] = (int)((x >> 16) & 0x3ff) - 500; gS[i] = (short)((x >> 8) & 0x7fff) - 16000; gB[i] = (unsigned char)(x >> 20);
        if (i < 20) gD[i] = (double)((int)(x >> 12 & 0xfff) - 2000) / 16.0;
        if (i < 12) { gW[i] = x ^ 0xffff0000UL; gV[i] = ~x + (u32)i; }
    }
}
static void sumA(void) { int i; for (i = 0; i < 44; i++) { mix((u32)gA[i]); mix((u32)gB[i]); } }

int main(void) {
    static const int xs[] = { -5, -4, -1, 0, 1, 2, 3, 7, 8, 9, 99, 100, 101 };
    static const unsigned char txt[] = "abc a cab  bbq zzz";
    static const unsigned char txt2[] = "ccab ac  yx";
    int i, j, v[3], lo, hi;

    for (i = 0; i < 13; i++) { mix((u32)sw1(xs[i])); mix((u32)sw4((unsigned)xs[i])); }
    mix((u32)sw4(0x80000000U));
    v[0] = 2; v[1] = 9; v[2] = 0;
    for (i = 0; i < 24; i++) { mix((u32)sw2(i * 5 + 1, v)); mix((u32)v[0]); mix((u32)v[1]); }
    mix(sw3(txt, 18)); mix(sw3(txt2, 11)); mix(sw3(txt, 0));
    line("switch");

    v[0] = 6; v[1] = -700; v[2] = 250;
    for (i = -3; i <= 3; i++) for (j = 0; j < 3; j++) { mix((u32)ifa(j == 1 ? 0 : &v[j], i, 12 + j)); mix((u32)ifa(&v[2 - j], j, -900)); }
    mix((u32)g1); mix((u32)g2);
    for (i = 0; i < 40; i++) { mix(ifb((u32)i)); mix((u32)ifc(i - 20, 7 - i / 3)); mix((u32)ifc(i, i)); }
    for (i = -6; i < 7; i++) mixd(ifd((double)i * 0.75, (i64)i * 3 - 2));
    line("if");

    mixd(dd(0.37, 1.61, 25)); mixd(dd(-2.5, 0.125, 9)); mixd(dd(1.0, 1.0, 0));
    mixl(ll(0x123456789abcdef0ULL, 0xfedcba987ULL, 40)); mixl(ll(1, 3, 7)); mixl(ll(0, 0, 3));
    mixd(conv(-123456789012LL, 3.75, 70000U, 1.5f)); mixd(conv(5, -0.001, 0U, -2.25f));
    mixd(six(1.5, -2.25, 3.0, 1234567LL, -89LL, 0.5)); mixd(six(0.0, 1.0, -1.0, -5LL, 5LL, 2.0));
    line("wide");

    for (i = 1; i < 9; i++) for (j = 0; j < 5; j++) mix((u32)callmix(i, j * 3 - 4));
    mix((u32)ack(2, 3)); mix((u32)ack(1, 5)); mix((u32)iseven(57)); mix((u32)isodd(57)); mix((u32)iseven(0));
    v[0] = 4; v[1] = -1; v[2] = 3;
    mix((u32)early(0, 3)); mix((u32)early(v, 0)); mix((u32)early(v, 3)); mix((u32)early(v, 1));
    mix((u32)er(3, 3)); mix((u32)er(3, 4)); mix((u32)vsum(0)); mix((u32)vsum(5, 1, -2, 3, 40, 500));
    mixd(vsumd(3, 0.5, -1.25, 100.0)); mix((u32)order()); mix((u32)loc(7)); mix((u32)loc(-3));
    mix((u32)viaptr(leaf3, 5)); mix((u32)viaptr(leaf3, -2));
    line("calls");

    for (i = -4; i < 5; i++) mixd(fb((double)i * 3.3));
    mixd(fabs(-0.0)); mixd(fabs(-HUGE_VAL)); mixd(fp(-3.25)); mixd(fabs((double)(-7)) + fabs(2.5f));
    line("fabs");

    for (i = 0; i < 4; i++) for (j = 0; j < 4; j++) mix((u32)sj(i, j));
    line("setjmp");

    fill(); step1(40); sumA(); step2(gA + 1, gA, 30); sumA(); step2(gA, gA + 1, 30); sumA(); step2(gA, gA + 12, 0);
    mix((u32)step3(41)); mix((u32)step3(0)); sumA(); mix(step4(40)); mix(step4(1)); sumA();
    mixd(step5(20)); mixd(step5(1)); for (i = 0; i < 20; i++) mixd(gD[i]);
    step6(250); step6(5); step6(6); sumA(); alias(&gA[3], 9); alias(&gA[43], 43); sumA();
    for (i = 0; i <= 12; i += 3) { mix(wadd(gR, gW, gV, i)); mix(mulw(gW, gR, 0xfffffff1UL + (u32)i, i)); for (j = 0; j < 12; j++) { mix(gR[j]); mix(gW[j]); } }
    gW[0] = 0xffffffffUL; gW[1] = 0xffffffffUL; gV[0] = 1; gV[1] = 0; mix(wadd(gR, gW, gV, 2)); mix(gR[0]); mix(gR[1]);
    mix((u32)minmax(gA, 44, &lo, &hi)); mix((u32)lo); mix((u32)hi); mix((u32)minmax(gA + 7, 1, &lo, &hi)); mix((u32)lo);
    mix((u32)count(txt)); mix((u32)count(txt2)); mix((u32)count(txt + 18));
    line("loops");
    return 0;
}

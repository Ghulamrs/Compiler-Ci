/* fast31td - calls and returns for the C6747 at -O1 and -O2 (c90 1.31): functions with no frame, operands held in
   saved registers across calls, the callee's word kept in the frame, arms without an else, the return address read
   back early. Expected output: cl /Od. */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

typedef struct { int a, b, c; } Three;
static int g1 = 7;

/* no frame: parameters and locals in registers, with work enough to push */
static int least(int a, int b) { return a < b ? a : b; }
static int most(int a, int b) { return a > b ? a : b; }
static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int poly(int x, int y, int z) { return (x * y + z) * (x - y * z) + ((x ^ y) & (y | z)) - (x + 1) * (y + 2) * (z + 3); }
static unsigned mix(unsigned a, unsigned b, unsigned c, unsigned d) { unsigned t = a ^ (b << 3); t += (c >> 2) * d; t ^= t >> 7; return t * 2654435761u + (a & d); }
static long long wide(long long a, long long b) { return a * 3 + b / 2 - (a ^ b); }
static double dbl(double a, double b) { return a * b + a / 4.0 - b; }
static float flt(float a, float b) { return a * b - a + b / 2.0f; }
static int global(int x) { g1 += x; return g1 * 2; }
static int addr(int x) { int t = x; int *p = &t; *p += 3; return t * 2; }      /* a local in memory: a frame */
static int eight(int a, int b, int c, int d, int e, int f, int g, int h) { return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h; }
static int tail(int a, int b) { if (a > b) return a - b; if (a == b) return 0; return b - a; }
static int nothing(void) { return 42; }
static void store(int *p, int v) { *p = v; }

/* operands held across calls: more of them than registers, of every narrow kind, with calls inside calls */
static int hold2(int x) { return least(x, 9) + most(x, 3); }
static int hold9(int x) {
    return least(x, 1) + (most(x, 2) * (clamp(x, 0, 5) - (poly(x, 2, 3) ^ (least(x, 4) + (most(x, 5) - (clamp(x, 1, 9) * (least(x, 7) + most(x, 8))))))));
}
static int holdlocals(int a, int b, int c, int d) {
    int p = a + b, q = b * c, r = c - d, s = d ^ a, t = a * d, u = b - c;       /* six locals for the saved registers */
    int i;
    for (i = 0; i < 3; i++) { p += least(q, r) + most(s, t) * clamp(u, -5, 5); q ^= p; r += q & 15; s -= r; t += s; u ^= t; }
    return p + q + r + s + t + u + least(p, q) * (most(r, s) + clamp(t, u, 100));
}
static float holdf(float x) { return flt(x, 2.0f) + flt(x, 3.0f) * flt(1.5f, x); }
static double holdd(double x) { return dbl(x, 2.0) + dbl(x, 3.0) * dbl(1.5, x); }
static long long holdw(long long x) { return wide(x, 5) + wide(x, 7) * wide(3, x); }
static const char *names[] = { "zero", "one", "two", "three" };
static const char *name(int i) { return names[i & 3]; }
static int holdp(int i) { return (int)(name(i)[0] + name(i + 1)[1]) + (int)strlen(name(i + 2)); }
static unsigned char byte(int v) { return (unsigned char)(v * 37); }
static int holdc(int v) { return byte(v) + byte(v + 1) * 2 - byte(v + 2); }
static int nested(int x) { return least(most(x, least(x, 5)), clamp(most(x, 2), least(x, 1), most(x, 8))) + eight(least(x, 1), most(x, 2), x, clamp(x, 0, 3), 5, 6, most(x, 7), 8); }
static int viaptr(int (*f)(int, int), int a, int b) { return f(a, b) + f(b, a) * 3 - f(a, a); }
static int sum(int n, ...) { va_list ap; int s = 0; va_start(ap, n); while (n-- > 0) s += va_arg(ap, int); va_end(ap); return s; }
static int variadic(int x) { return sum(2, x, 1) + sum(8, x, 2, 3, 4, 5, 6, 7, 8) * sum(0) + sum(3, least(x, 2), most(x, 3), x); }
static Three three(int x) { Three t; t.a = x; t.b = x * 2; t.c = x * 3; return t; }
static int structs(int x) { return three(x).a + three(x + 1).b * three(x + 2).c; }
static int logic(int x) { return (least(x, 3) > 1 && most(x, 3) < 9) + (least(x, 0) || most(x, 0)) * 2 + (x > 4 ? least(x, 7) : most(x, 1)); }

/* recursion: an early return, two calls with a value held, several ways to the epilogue, and depth */
static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
static int ack(int m, int n) { if (m == 0) return n + 1; if (n == 0) return ack(m - 1, 1); return ack(m - 1, ack(m, n - 1)); }
static int depth(int n) { return n == 0 ? 0 : 1 + depth(n - 1); }
static int tree(int n, int k) { if (n <= 0) return k; if (n == 1) return k + 1; if (k > 1000) return k - tree(n - 2, 1); return tree(n - 1, k + 1) + tree(n - 2, k + 2) - tree(n - 3, k + 3); }
static void fill(int *a, int n, int v) { if (n == 0) return; store(a, v); fill(a + 1, n - 1, v * 3 + 1); }
/* an arm with no else, with one, and one that calls */
static int arms(int x, int y) { int r = x; if (x > y) r = y; if (x == 3) r += 5; if (y < 0) { r -= y; r *= 2; } if (x > 10) r = least(r, 4); else r++; return r; }

/* a way out before the frame: on one argument and on several, with a result worked out, of every width, and none */
static unsigned sink;      /* summed, so that the order two calls of one expression are made in does not show */
static void note(int v) { sink += (unsigned)v * 2654435761u + 1u; }
static int early1(const int *p) { if (p == 0) return -1; return least(*p, 5) + most(*p, 2); }
static int early2(int a, int b, int c) { if (a + b > c * 2) return a * 3 - b; return least(a, b) + most(b, c) + early2(a + 3, b, c + 1) % 7; }
static int early3(int a, int b) { if (a == b) return 0; note(a); return most(a, b) - least(a, b); }
static void early4(int *p, int n) { if (n <= 0) return; *p += n; note(*p); early4(p, n - 2); }
static long long early5(long long a, int k) { if (a < k) return a * 2; return early5(a / 2, k) + 1; }
static double early6(double x, int n) { if (n == 0) return x; return early6(x * 0.5 + 1.0, n - 1); }
static int early7(int a, int b, int c, int d, int e, int f, int g, int h) { if (h == 0) return a + g; return early7(b, c, d, e, f, g, h, 0) + least(a, h); }
static unsigned early8(unsigned char c, short s) { if (c > 200 || s < -5) return (unsigned)c + (unsigned)(s & 255); return early8((unsigned char)(c + 90), (short)(s - 3)) + 1u; }
static int early9(int a) { int r = a * 2; if (r > 10) return r; note(r); return early9(a + 3) + r; }

int main(void) {
    int i, a[6]; unsigned h = 0; long long w = 0; double d = 0; float f = 0;
    for (i = -4; i < 12; i++) {
        h = h * 31u + (unsigned)(least(i, 3) + most(i, 3) * 2 + clamp(i, 0, 7) * 3 + tail(i, 4) + tail(4, i));
        h = h * 31u + (unsigned)poly(i, i + 2, 5 - i) + mix((unsigned)i, 77u, (unsigned)(i * i), 5u);
        h = h * 31u + (unsigned)(global(i) + addr(i) + eight(i, 1, 2, 3, 4, 5, 6, i) + nothing());
        h = h * 31u + (unsigned)(hold2(i) + hold9(i) + holdlocals(i, 3, i + 1, 7) + holdp(i) + holdc(i) + nested(i));
        h = h * 31u + (unsigned)(viaptr(least, i, 2) + viaptr(most, i, 2) + variadic(i) + structs(i) + logic(i) + arms(i, 5 - i));
        w += wide(i, 1000000007LL * i) + holdw(i);
        d += dbl(i, 0.5) + holdd(i * 0.25);
        f += flt((float)i, 0.5f) + holdf((float)i * 0.25f);
    }
    printf("calls %u %d\n", h, g1);
    printf("wide %lld %.6f %.4f\n", w, d, (double)f);
    printf("fib %d %d %d\n", fib(0), fib(1), fib(17));
    printf("ack %d %d\n", ack(2, 3), ack(3, 3));
    printf("depth %d %d\n", depth(0), depth(3000));
    printf("tree %d %d\n", tree(12, 0), tree(3, 2000));
    { int z = 5, y = 9; long long e5 = 0; double e6 = 0; h = 0;
      for (i = -3; i < 9; i++) {
        h = h * 31u + (unsigned)(early1(i & 1 ? &z : 0) + early1(&y) + early2(i, 4, 2) + early3(i, 3) + early3(3, i));
        early4(&z, i); h = h * 31u + (unsigned)z + (unsigned)early7(i, 1, 2, 3, 4, 5, 6, i & 3) + early8((unsigned char)(i * 40), (short)(i - 2)) + (unsigned)early9(i);
        e5 += early5(1000LL * i + 7, 13); e6 += early6(i * 1.5, i & 3);
      }
      printf("early %u %u %lld %.5f\n", h, sink, e5, e6); }
    fill(a, 6, 2);
    printf("fill %d %d %d %d %d %d\n", a[0], a[1], a[2], a[3], a[4], a[5]);
    return 0;
}

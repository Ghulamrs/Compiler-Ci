/* c90 1.30, locals in registers: integer, pointer, char and short locals, parameters in registers and on the stack,
   addresses taken, setjmp, recursion - every result printed, the same at -O0, -O1 and -O2 and as cl prints it */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <setjmp.h>
typedef unsigned int u32; typedef unsigned char u8; typedef unsigned short u16;
struct P { int x; short y; char c; unsigned u; long long w; double d; struct P *next; int a[4]; };
static int g[64]; static short gs[32]; static u8 gb[64]; static struct P gp[6]; static double gd[16];
static int sink(int a, int b, int c, int d, int e, int f, int h) { return a - 2 * b + 3 * c - 4 * d + 5 * e - 6 * f + 7 * h; }
static long long wide(long long a, int b, long long c, u32 d, short e, char f) { long long s = a; int k; for (k = 0; k < 5; k++) { s = s * 3 + b; s ^= c >> k; s += d; s -= e; s += f; d += 0x40000000u; b--; e++; f--; } return s; }
static int chars(const char *s) { u32 n = 0; char c; signed char sc = -3; unsigned char uc = 250; short sh = -30000; u16 us = 65530;
    while ((c = *s++) != 0) { n = n * 31 + c; sc--; uc++; sh -= 7; us += 3; n ^= (u32)sc; n += uc; n -= (u32)sh; n += us; }
    return (int)n; }
static u32 unsig(u32 a, u32 b) { u32 i, s = 0; for (i = 0; i < 40; i++) { s += a >> (i & 7); s ^= b << (i & 3); a = a * 1664525u + 1013904223u; b -= 0x9e3779b9u; if (a > b) s++; if ((int)a > (int)b) s += 2; s = (s << 5) | (s >> 27); } return s; }
static int sgn(int a, int b) { int i, s = 0; for (i = -20; i < 20; i++) { s += a / (i * 2 + 1); s -= b % (i * 2 + 1); s += a >> 3; s ^= (int)((u32)b << 2); a -= 1000003; b += 777; if (a < b) s--; if (i == 0) continue; if (s == 12345) break; s = -s + i; } return s; }
static int ptrs(int *p, int n) { int *q = p + n, *r, s = 0; for (r = p; r < q; r++) { s += *r; *r = s; } while (q > p) { --q; s ^= *q; q[0] += 1; } r = &p[n / 2]; s += r[-1] + r[1] + (int)(r - p); return s; }
static int members(struct P *p, int n) { int i, s = 0; struct P *q; for (i = 0; i < n; i++) { p[i].x = i * 3; p[i].y = (short)(i - 2); p[i].c = (char)(i * 50); p[i].u = 4000000000u - i; p[i].w = (long long)i << 33; p[i].d = i / 4.0; p[i].next = &p[(i + 1) % n]; p[i].a[i % 4] = i; }
    for (q = p, i = 0; i < 2 * n; i++, q = q->next) { s += q->x + q->y + q->c + (int)(q->u >> 20) + (int)(q->w >> 30) + (int)(q->d * 8) + q->a[i % 4]; q->x++; q->y--; q->a[(i + 1) % 4] += s; }
    return s; }
static int sw(int v) { int r = 0, i; for (i = 0; i < 12; i++) { switch ((v + i) % 7) { case 0: r += 1; break; case 1: r += v; case 2: r ^= i; break; case 3: continue; case 5: r -= 9; goto out; default: r *= 3; } r++; } out: return r; }
static int cond(int a, int b, int c) { int r = a > b ? a : b, t = (a && b) || c, u = !a + !b + !c; r += c ? r : -r; r += (a < b) + (b <= c) + (c == a) + (a != b) + (a >= c) * 4; return r * 16 + t * 4 + u; }
static double flt(int n) { double s = 0, t = 1; float f = 0.5f; int i; for (i = 1; i <= n; i++) { s += t / i; t = -t * 1.5; f = f * 0.9f + (float)i; gd[i & 15] += s; } return s + f + gd[3]; }
static int addr(int n) { int a = n, b = n * 2, *p = &a, i; for (i = 0; i < 3; i++) { *p += b; b++; p = (i & 1) ? &a : &b; } return a + b; }
static jmp_buf jb; static void thrower(int v) { longjmp(jb, v); }
static int jumps(int n) { volatile int kept = n; int plain = n * 2, r; r = setjmp(jb); if (r == 0) { kept += 5; plain += 1; thrower(7); } return r * 1000 + kept + (plain > 0); }
static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
static int cmpi(const void *a, const void *b) { int x = *(const int *)a, y = *(const int *)b; return x < y ? -1 : x > y; }
static int many(int a, int b, int c, int d, int e, int f, int h, int i, int j) { int s = 0, k; for (k = 0; k < 3; k++) s += sink(a + k, b, c - k, d, e ^ k, f, h) + i * j - k; return s; }
static int shifts(int a, u32 b, long long c) { int i, s = 0; for (i = 0; i < 31; i++) { s += (int)((u32)a << (i & 15)); s ^= a >> i; s += (int)(b >> i); s -= (int)(c >> (i * 2)); s += (int)((long long)((unsigned long long)c << i) >> 40); a = a * 5 - 1; a >>= 1; b <<= 1; b |= 1; c = (long long)((unsigned long long)c * 3u) - i; a &= 0x7ffffff; a |= 64; a ^= i; a += 3; a -= 1; a *= 3; } return s; }
static char small(char c, short s, u8 b, u16 w) { int i; for (i = 0; i < 300; i++) { c += 7; s -= 13; b += 200; w += 60000; c ^= (char)s; s += b; b ^= (u8)w; w -= c; c++; s--; b++; w--; } printf("small %d %d %d %d\n", c, s, b, w); return c; }
static int nested(int n) { int i, j, k, s = 0; for (i = 0; i < n; i++) for (j = i; j < n; j++) { k = 0; do { s += g[(i + j + k) & 63] * (k + 1); k++; } while (k < 3); if (s & 1) s += gs[j & 31]; else s -= gb[i & 63]; } return s; }
int main(void) {
    int i, v[16]; char buf[64];
    for (i = 0; i < 64; i++) { g[i] = i * i - 40 * i + 7; gb[i] = (u8)(i * 37); } for (i = 0; i < 32; i++) gs[i] = (short)(i * 1000 - 16000);
    printf("sink %d\n", sink(1, 2, 3, 4, 5, 6, 7));
    printf("wide %lld %lld\n", wide(123456789012345LL, -7, -99887766554433LL, 4000000000u, -32000, -100), wide(-1, 1, 1, 1u, 1, 1));
    printf("chars %d %d\n", chars("The quick brown fox \377\200 jumps"), chars(""));
    printf("unsig %u %u\n", unsig(0xdeadbeefu, 12345u), unsig(1, 0xffffffffu));
    printf("sgn %d %d\n", sgn(2000000000, -2000000000), sgn(-5, 5));
    for (i = 0; i < 16; i++) v[i] = (i * 7919) % 31 - 15;
    printf("ptrs %d %d %d\n", ptrs(v, 16), v[0], v[15]);
    printf("members %d %d %d\n", members(gp, 6), gp[2].x, gp[5].a[1]);
    printf("sw %d %d %d %d\n", sw(0), sw(3), sw(-4), sw(100));
    printf("cond %d %d %d\n", cond(1, 2, 3), cond(0, -5, 0), cond(7, 7, 7));
    printf("flt %.6f\n", flt(30));
    printf("addr %d\n", addr(10));
    printf("jumps %d\n", jumps(3));
    printf("fib %d\n", fib(20));
    qsort(v, 16, sizeof v[0], cmpi); printf("qsort %d %d %d\n", v[0], v[7], v[15]);
    printf("many %d\n", many(1, 2, 3, 4, 5, 6, 7, 8, 9));
    printf("shifts %d\n", shifts(12345, 0x80000001u, -123456789012LL));
    printf("small %d\n", small('a', -5, 3, 9));
    printf("nested %d\n", nested(20));
    sprintf(buf, "%d-%s-%c", 42, "x", 'y'); printf("%s %d\n", buf, (int)strlen(buf));
    return 0;
}

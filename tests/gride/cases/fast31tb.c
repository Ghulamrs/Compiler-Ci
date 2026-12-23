/* c90 1.31, the C6747 at -O1 and -O2: loops of every trip count from 0 to 40 over global arrays and through pointers
   that overlap, a store read back one to four turns later, steps other than one, loops that leave on what they load;
   switches dense and sparse, compare chains with work between, code after branches taken and not taken, calls and
   returns of small functions. As cl /Od prints it. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define M 48
short sa[M], sb[M]; int ia[M], ib[M], ic[M]; float fa[M], fb[M], fc[M]; double da[M], dvb[M]; unsigned char ua[M], ub[M]; char text[M];
static unsigned bitsf(float f) { union { float f; unsigned u; } v; v.f = f; return v.u; }
static unsigned bitsd(double d) { union { double d; unsigned u[2]; } v; v.d = d; return v.u[0] * 31u + v.u[1]; }
static void fill(void) { int i; unsigned r = 12345u;
    for (i = 0; i < M; i++) { r = r * 1103515245u + 12345u; sa[i] = (short)(r >> 16); sb[i] = (short)(r >> 7); ia[i] = (int)(r >> 9) - 300000; ib[i] = (int)(r >> 3) & 0xfffff; ic[i] = i * 3 - 7;
        fa[i] = (float)((r >> 8) & 1023) / 64.0f; fb[i] = (float)((r >> 4) & 511) / 32.0f - 4.0f; fc[i] = (float)i * 0.25f; da[i] = (double)((r >> 5) & 4095) / 16.0; dvb[i] = 3.0 - (double)i / 8.0;
        ua[i] = (unsigned char)(r >> 11); ub[i] = (unsigned char)(i * 37 + 5); text[i] = (char)('a' + (i * 7) % 26); } text[M - 1] = 0; }

static unsigned dot(int n) { int i, s = 0; for (i = 0; i < n; i++) s += sa[i] * sb[i] >> 4; return (unsigned)s; }
static unsigned absd(int n) { int i; unsigned s = 0; for (i = 0; i < n; i++) s += (unsigned)abs(ia[i] - ib[i]); return s; }
static unsigned axpy(int n) { int i; unsigned s = 0; for (i = 0; i < n; i++) fb[i] = fb[i] * 0.5f + fa[i]; for (i = 0; i < M; i++) s = s * 3u + bitsf(fb[i]); return s; }
static unsigned dsum(int n) { int i; double s = 0.25; for (i = 0; i < n; i++) s += da[i] * dvb[i]; return bitsd(s); }
static unsigned fsum(int n) { int i; float s = 0.5f; for (i = 0; i < n; i++) s += fa[i] * fc[i] - fb[i]; return bitsf(s); }
static unsigned bytes(int n) { int i; unsigned s = 0; for (i = 0; i < n; i++) { ub[i] = (unsigned char)(ua[i] + ub[i]); s += ub[i] ^ (unsigned)i; } return s; }
static unsigned back1(int n) { int i; unsigned s = 0; for (i = 1; i < n; i++) ic[i] = ic[i - 1] + ia[i]; for (i = 0; i < M; i++) s = s * 5u + (unsigned)ic[i]; return s; }
static unsigned back2(int n) { int i; unsigned s = 0; for (i = 2; i < n; i++) fc[i] = fc[i - 2] * 0.5f; for (i = 0; i < M; i++) s = s * 7u + bitsf(fc[i]); return s; }
static unsigned back3(int n) { int i; unsigned s = 0; for (i = 3; i < n; i++) ic[i] = ic[i - 3] - ic[i]; for (i = 0; i < M; i++) s = s * 5u + (unsigned)ic[i]; return s; }
static unsigned back4(int n) { int i; unsigned s = 0; for (i = 4; i < n; i++) da[i] = da[i - 4] * 0.5 + dvb[i]; for (i = 0; i < M; i++) s = s * 3u + bitsd(da[i]); return s; }
static unsigned ahead(int n) { int i; unsigned s = 0; for (i = 0; i < n; i++) ic[i] = ic[i + 2] + 1; for (i = 0; i < M; i++) s = s * 5u + (unsigned)ic[i]; return s; }
/* through pointers that may overlap, and do */
static void addp(int *d, const int *a, const int *b, int n) { int i; for (i = 0; i < n; i++) d[i] = a[i] + b[i]; }
static void scalep(float *d, const float *a, int n) { int i; for (i = 0; i < n; i++) d[i] = a[i] * 1.5f + 1.0f; }
static void copyb(unsigned char *d, const unsigned char *s, int n) { while (n-- > 0) *d++ = *s++; }
static unsigned overlap(int n) { int i; unsigned s = 0;
    addp(ic + 1, ic, ia, n); addp(ic, ic + 2, ic + 1, n); addp(ic + 3, ic + 3, ic, n); scalep(fc + 1, fc, n); scalep(fc, fc + 3, n); copyb(ub + 1, ub, n); copyb(ub, ub + 2, n);
    for (i = 0; i < M; i++) s = s * 3u + (unsigned)ic[i] + bitsf(fc[i]) + ub[i]; return s; }
static unsigned down(int n) { int i; unsigned s = 0; for (i = n - 1; i >= 0; i--) s = s * 3u + (unsigned)ia[i]; return s; }
static unsigned by3(int n) { int i; unsigned s = 0; for (i = 0; i < n; i += 3) s += (unsigned)(ia[i] ^ ib[i]); return s; }
static unsigned uns(unsigned n) { unsigned i, s = 0; for (i = 0; i < n; i++) s += sa[i] + (unsigned)ua[i] * i; return s; }
static unsigned strides(int n, int k) { int j; unsigned c = 0; memset(ub, 1, sizeof ub); for (j = k + k; j < n; j += k) { ub[j] = 0; c++; } for (j = 0; j < M; j++) c = c * 2u + ub[j]; return c; }
static unsigned nest(int n) { int i, j, k; double s; unsigned r = 0;
    for (i = 0; i < n; i++) for (j = 0; j < n; j++) { s = 0; for (k = 0; k < n; k++) s += da[i * 6 + k] * dvb[k * 6 + j]; r = r * 3u + bitsd(s); } return r; }
static int scan(const int *a, int p, int i) { while (a[i] < p) i++; return i; }
static int scanb(const int *a, int p, int j) { while (a[j] > p) j--; return j; }
static int len(const char *p) { int n = 0; while (*p) { p++; n++; } return n; }
static void sort(int *a, int lo, int hi) { int i = lo, j = hi, p = a[(lo + hi) / 2], t;
    while (i <= j) { while (a[i] < p) i++; while (a[j] > p) j--; if (i <= j) { t = a[i]; a[i] = a[j]; a[j] = t; i++; j--; } }
    if (lo < j) sort(a, lo, j); if (i < hi) sort(a, i, hi); }
/* switches */
static int vowels(const char *p) { int n = 0; for (; *p; p++) switch (*p) { case 'a': case 'e': case 'i': case 'o': case 'u': n++; break; case 'z': n += 2; } return n; }
static int dense(int v) { switch (v) { case 0: return 10; case 1: return 11; case 2: v += 5; case 3: return v * 2; case 4: break; case 5: return -1; default: return v - 100; } return 77; }
static int sparse(int v) { int r = 1; switch (v) { case -70000: r = 2; break; case -1: r = 3; case 7: r += 4; break; case 1000: r = 5; break; case 40000: r = 6; break; case 0x7fffffff: r = 7; break; default: r = 8; case 12: r += 9; } return r; }
static int nodefault(int v) { int r = 0; switch (v) { case 3: r = 1; break; case 9: r = 2; break; case 27: r = 3; break; } return r + v; }
static int chars(char c) { switch (c) { case 'x': return 1; case '\n': return 2; case -3: return 3; case 0: return 4; } return 5; }
static int inner(int a, int b) { int r = 0; switch (a) { case 1: switch (b) { case 1: r = 11; break; case 2: r = 12; break; default: r = 19; } break; case 2: r = 20; if (b) break; r = 21; break; default: r = b; } return r; }
/* a compare chain with work between the compares */
static int ladder(int v, int *out) { if (v == 1) { out[0]++; return 1; } out[1]++; if (v == 2) { out[2] += v; return 2; } if (v == 3) return 3; out[3]--; if (v == 4) { out[0] = out[1] + out[2]; return 4; } return out[3]; }
/* code after branches taken and not taken: stores, loads, calls, steps */
int g1, g2, g3[4];
static int touch(int v) { g2 += v; return g2; }
static int after(int a, int b, int *p) { int r = 0;
    if (a > b) { g1 = a; p[0] = b; } else { g1 = b; p[1] = a; }
    if (a == 0) r = touch(b); if (b == 0) g3[1] = touch(a) + p[0];
    if (a < 0) { p[2]++; if (b < 0) p[3]--; else r += p[2]; }
    if (a & 1) r += g3[a & 3]; else g3[b & 3] = r + a;
    while (a > 3 && r < 100) { r += a; a--; if (r & 4) continue; g3[0]++; }
    return r + g1 + g2; }
static int least(int a, int b) { return a < b ? a : b; }
static int most(int a, int b) { return a > b ? a : b; }
static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
static int ack(int m, int n) { return m == 0 ? n + 1 : n == 0 ? ack(m - 1, 1) : ack(m - 1, ack(m, n - 1)); }
static int nine(int a, int b, int c, int d, int e, int f, int g, int h, int i) { return least(a, b) + most(c, d) * clamp(e, f, g) - h + i; }
static unsigned code(void) { static const unsigned char prog[] = { 1, 3, 1, 5, 3, 2, 1, 7, 3, 2, 4, 0, 5 }; int st[16]; int pc = 0, sp = 1, left = 50, op; st[0] = 1;
    for (;;) { op = prog[pc++]; switch (op) {
        case 1: st[sp++] = prog[pc++]; break;
        case 2: sp--; st[sp - 1] += st[sp]; break;
        case 3: st[0] = (int)((unsigned)st[0] * 31u + (unsigned)st[sp - 1]); break;
        case 4: pc = --left > 0 ? prog[pc] : pc + 1; if (left > 0) sp = 1; break;
        default: return (unsigned)st[0]; } } }

/* an arm with no else under a copy of its condition, in a loop: `a && b` of two constants, the statement of the random
   check's seed 87 (c90 and cpp11, C6747, -O2), where the pipeliner renamed the copy to a register that cannot be a
   predicate. This function alone is not pipelined that way; the seed is the reproduction. */
static unsigned amr[8] = { 3u, 9u, 256u, 77u, 255u, 12u, 5u, 1969082785u };
static long long aml[8] = { 1, -2, 3, -4, 5, -6, 7, -8 };
static long long amg;
static int amp(signed char p0, int l0) { int i;
    for (i = 0; i < 7; i++) {
        amg = (long long)(int)((unsigned)((637060440 && 1536977773u) <= (p0 ^ amr[7])) * (unsigned)p0);
        { long long *p = &aml[4]; *p = (long long)((unsigned long long)(6ULL && 0) + (unsigned long long)aml[(unsigned)p0 & 7]); p++; *p = *p ^ (long long)l0; }
    }
    return (int)amg + (int)aml[5] * 3 + (int)aml[4]; }
/* a flag set on one condition and then on another, carried to the next turn: `c = s < a; .. if (r < s) c = 1; carry = c`.
   The second assignment is an arm with no else, so the body has no branch and the pipeliner takes it; its test for a
   copy nothing reads again took the predicated write for the end of the first value and dropped `c = s < a` - the
   carry was whatever the register held (RTS6x's fma built by cpp11, found by cpp11's C6747 conformance; c90 at -O2 too). */
typedef struct { unsigned long long w[4]; } Wide;
void wadd(Wide *a, const Wide *b) { unsigned long long carry = 0; int i;
    for (i = 0; i < 4; i++) { unsigned long long s = a->w[i] + b->w[i]; unsigned long long c = s < a->w[i] ? 1 : 0;
        a->w[i] = s + carry; if (a->w[i] < s) c = 1; carry = c; } }
void wadd32(unsigned *a, const unsigned *b, int n) { unsigned carry = 0; int i;
    for (i = 0; i < n; i++) { unsigned s = a[i] + b[i]; unsigned c = s < a[i] ? 1u : 0u;
        a[i] = s + carry; if (a[i] < s) c = 1; carry = c; } }
static Wide wx = { { 0xffffffffffffffffULL, 0xffffffffffffffffULL, 5, 0x8000000000000000ULL } };
static const Wide wy = { { 1, 0, 0xfffffffffffffffaULL, 0x7fffffffffffff12ULL } };
static unsigned wp[9] = { 0xffffffffu, 0xffffffffu, 7, 0x80000000u, 1, 0xfffffff0u, 15, 0, 3 };
static const unsigned wq[9] = { 1, 0, 0xfffffff8u, 0x7fffffffu, 2, 16, 0xfffffff0u, 0xffffffffu, 4 };
int main(void) {
    int n, k, out[4] = { 0, 0, 0, 0 }; unsigned h;
    for (n = 0; n <= 40; n++) { fill();
        h = dot(n); h = h * 3u + absd(n); h = h * 3u + axpy(n); h = h * 3u + dsum(n); h = h * 3u + fsum(n); h = h * 3u + bytes(n);
        printf("%d: %u", n, h);
        h = back1(n); h = h * 3u + back2(n); h = h * 3u + back3(n); h = h * 3u + back4(n); h = h * 3u + ahead(n); printf(" %u", h);
        h = overlap(n); h = h * 3u + down(n); h = h * 3u + by3(n); h = h * 3u + uns((unsigned)n); printf(" %u", h);
        h = 0; for (k = 1; k < 9; k++) h = h * 3u + strides(n, k); printf(" %u", h);
        printf(" %u\n", n <= 6 ? nest(n) : 0u); }
    fill(); ia[M - 1] = 0x7fffffff; ia[0] = -0x7fffffff - 1;
    printf("scan %d %d %d %d %d\n", scan(ia, -200000, 1), scan(ia, 0, 5), scanb(ia, 100000, M - 2), scanb(ia, -250000, 20), len(text) + len("") + len(text + 40));
    sort(ia, 0, M - 1); h = 0; for (n = 0; n < M; n++) h = h * 3u + (unsigned)ia[n]; printf("sort %u %d %d\n", h, ia[0], ia[M - 1]);
    printf("vowels %d %d %d\n", vowels(text), vowels("zzzaeiouxyz"), vowels(""));
    for (n = -2; n < 8; n++) printf("%d ", dense(n)); printf("\n");
    printf("%d %d %d %d %d %d %d %d %d\n", sparse(-70000), sparse(-1), sparse(7), sparse(1000), sparse(40000), sparse(0x7fffffff), sparse(12), sparse(5), sparse(-70001));
    printf("%d %d %d %d %d\n", nodefault(3), nodefault(9), nodefault(27), nodefault(4), nodefault(-27));
    printf("%d %d %d %d %d %d\n", chars('x'), chars('\n'), chars((char)-3), chars(0), chars('y'), chars((char)253));
    for (n = 0; n < 4; n++) for (k = 0; k < 4; k++) printf("%d ", inner(n, k)); printf("\n");
    for (n = 0; n < 7; n++) printf("%d ", ladder(n, out)); printf("%d %d %d %d\n", out[0], out[1], out[2], out[3]);
    for (n = -3; n < 9; n += 2) for (k = -1; k < 3; k++) printf("%d ", after(n, k, out)); printf("\n%d %d %d %d %d %d %d %d\n", out[0], out[1], out[2], out[3], g3[0], g3[1], g3[2], g3[3]);
    printf("%d %d %d %d %d %d %u\n", least(3, -4), most(3, -4), clamp(5, 1, 3), fib(12), ack(2, 3), nine(1, 2, 3, 4, 5, 6, 7, 8, 9), code());
    { int r1 = amp(1, 40), r2 = amp(-3, 7), r3 = amp(0, -1); printf("amp %d %d %d %d\n", r1, r2, r3, (int)aml[5]); }
    wadd(&wx, &wy); printf("wide"); for (n = 0; n < 4; n++) printf(" %08x%08x", (unsigned)(wx.w[n] >> 32), (unsigned)wx.w[n]);
    wadd32(wp, wq, 9); for (n = 0; n < 9; n++) printf(" %x", wp[n]); printf("\n");
    return 0;
}

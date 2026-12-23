/* c90 1.30, locals in registers: structs by value, bit-fields, every index type, loops left every way, compound
   assignment, calls through pointers, a variadic function, _alloca, division by powers of two - every result printed,
   as cl prints it */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <malloc.h>
typedef unsigned int u32; typedef unsigned char u8;
struct B { unsigned a : 3; int b : 5; unsigned c : 12; int d; };
struct S { int x, y; double z; char name[12]; };
struct Big { int v[10]; };
static int tab[40]; static char txt[64]; static long long ll[8]; static struct S ss[5];
static struct S mk(int x, int y) { struct S s; int i; s.x = x; s.y = y; s.z = x * 0.5 + y; for (i = 0; i < 11; i++) s.name[i] = (char)('a' + (x + i) % 26); s.name[11] = 0; return s; }
static struct Big big(int n) { struct Big b; int i; for (i = 0; i < 10; i++) b.v[i] = n * i - 3; return b; }
static int sumbig(struct Big b, int k) { int i, s = 0; for (i = 0; i < 10; i++) s += b.v[i] * (i + k); return s; }
static int bits(int n) { struct B b; int i, s = 0; b.a = 0; b.b = 0; b.c = 0; b.d = 1; for (i = 0; i < n; i++) { b.a += 3; b.b -= 5; b.c += 1000; b.d ^= b.a + b.b + (int)b.c; s += b.a++; s -= b.b--; s ^= (int)b.c; } return s + b.d; }
static int idx(int n) { u8 ub = 250; signed char sc = -3; unsigned short us = 5; u32 ui = 3; long long li = 2; int s = 0, i; int *mid = tab + 20;
    for (i = 0; i < n; i++) { s += tab[ub & 31]; s += mid[sc]; s += tab[us]; s += tab[ui]; s += tab[li]; s += mid[-i]; s += mid[i - 3]; s += tab[i * 2 + 1]; s += (int)ll[i & 7]; s += txt[i * 3]; ub++; sc++; us += 2; ui += 3; li++; if (ui > 30) ui = 0; if (us > 35) us = 1; if (li > 39) li = 0; if (sc > 15) sc = -15; }
    return s; }
static int ctl(int n) { int i = 0, s = 0, j;
    while (i < n) { i++; if (i % 3 == 0) continue; if (i > 50) break; s += i; }
    do { s ^= i; i -= 7; if (i & 1) continue; s++; } while (i > 0);
    for (i = 0; i < n; i++) { for (j = 0; j < n; j++) { if (j == i) continue; if (j > i + 4) break; s += i * j; } if (s > 100000) goto done; }
    for (;;) { s--; if (s % 7 == 0) break; }
    for (i = n; i; i--) s += i & 3;
    i = 5; while (i--) s += i; j = 0; while (++j < 9) s -= j;
done: return s; }
static int logic(int a, int b, int c) { int s = 0, i; for (i = 0; i < 20; i++) { if (a > i && b < i || c == i) s += 1; if (!(a & 1) || (b ^ i) > 3 && c) s += 2; s += (a > b) ? (b > c ? 1 : 2) : (a > c ? 3 : 4); s += a++ > b-- ? i : -i; s += (a, b, c++); } return s; }
static int compound(int *p, int n) { int i, s = 1; long long w = 3; u32 u = 7; short h = 3; u8 b = 9;
    for (i = 0; i < n; i++) { p[i] += i; p[i] *= 3; p[i] -= s; p[i] <<= 1; p[i] >>= 1; p[i] |= 5; p[i] &= 0xfff; p[i] ^= i; p[i] /= 3; p[i] %= 97; s += p[i]; s *= 3; s /= 2; s %= 100003; s <<= 2; s >>= 1; s &= 0xffffff; s |= 1; s ^= i;
        w += s; w *= 5; w -= i; w /= 3; w %= 1000000007; w <<= 3; w >>= 2; w ^= u; w |= 1; w &= 0xffffffffffLL; u += s; u *= 3; u /= 7; u %= 1000; u <<= 3; u >>= 1; u ^= 0x55; h += (short)s; h *= 3; h >>= 1; b += (u8)h; b *= 5; b ^= (u8)i; s += (int)w + (int)u + h + b; ++s; --w; ++u; --h; ++b; }
    return s + (int)w + (int)u + h + b; }
static int fp1(int a) { return a * 2 + 1; } static int fp2(int a) { return a - 7; }
static int calls(int n) { int (*f[2])(int); int i, s = 0; int (*g)(int) = fp1; f[0] = fp1; f[1] = fp2; for (i = 0; i < n; i++) { s += f[i & 1](s + i); s += g(i); g = (i & 2) ? fp2 : fp1; } return s; }
static int vsum(int n, ...) { va_list ap; int s = 0, i; va_start(ap, n); for (i = 0; i < n; i++) s += va_arg(ap, int) * (i + 1); va_end(ap); return s; }
static int dyn(int n) { int i, s = 0; int *p = (int *)_alloca(n * sizeof(int)); for (i = 0; i < n; i++) p[i] = i * i; for (i = 0; i < n; i++) s += p[n - 1 - i] ^ i; return s; }
static int rec(int n, int a, int b, int c, int d, int e) { int k = n * 3 + a; if (n == 0) return a + b + c + d + e; k += rec(n - 1, b, c, d, e, k); return k - n; }
static int strs(char *d, const char *s) { char *p = d; int n = 0; while ((*p++ = *s++) != 0) n++; while (p > d) { p--; if (*p >= 'a' && *p <= 'z') *p -= 32; n += *p; } return n; }
static double mixed(int n) { double acc = 0; float f = 1.5f; int i; long long big_ = 1; u32 u = 0xfffffff0u; for (i = 0; i < n; i++) { acc += i * 0.25 + f; f += (float)i / 3; big_ = (big_ * 3 + i) & 0xffffffffffLL; u += 3; acc += (double)u / 1e9 + (double)(big_ & 255); if (acc > 1e6) acc /= 2; } return acc + f + (double)big_ + u; }
static int ptrdiff(char *a, char *b) { int n = (int)(b - a); int *x = tab + 3, *y = tab + 30; long long d = y - x; return n * 100 + (int)d + (x < y) + (a == b) + (y - 5 > x + 5); }
static u32 wrap(void) { u32 i, s = 0; int k; for (i = 4294967290u; i != 6; i++) s += i; for (k = 2147483640; k > 2147483630; k--) s ^= (u32)k; for (i = 10; i-- > 0;) s += tab[i]; return s; }
static void divs(void) { int i, s = 0; unsigned u = 0, v; long long w = 0, x; for (i = -70000; i < 70000; i += 37) { s += i / 2 + i / 8 * 3 + i / 1024 - i / 16384 + i % 8; v = (unsigned)i; u += v / 4 + v % 16 + v / 2 + v % 2; x = (long long)i * 100003; w += x / 2 + x / 4096 + x / 1073741824; }
  printf("divs %d %u %lld %d %d %d\n", s, u, w, -1 / 2, -7 / 4, 7 / 4); }
int main(void) {
    int i, loc[30]; struct S a, b; struct Big g; char buf[40];
    for (i = 0; i < 40; i++) tab[i] = i * 17 - 200; for (i = 0; i < 64; i++) txt[i] = (char)(i * 5 - 100); for (i = 0; i < 8; i++) ll[i] = ((long long)i << 35) + i;
    a = mk(3, 4); b = a; b.x += 10; ss[2] = b; ss[3] = mk(7, 8);
    printf("mk %d %d %.2f %s %d %s\n", a.x, a.y, a.z, a.name, ss[2].x, ss[3].name);
    g = big(5); printf("big %d %d\n", sumbig(g, 2), sumbig(big(-3), 0));
    printf("bits %d %d\n", bits(9), bits(1));
    printf("idx %d\n", idx(13));
    printf("ctl %d %d %d\n", ctl(10), ctl(60), ctl(0));
    printf("logic %d %d\n", logic(3, 9, 5), logic(-4, 0, 0));
    for (i = 0; i < 30; i++) loc[i] = i * 13 + 1;
    printf("compound %d %d\n", compound(loc, 30), loc[7]);
    printf("calls %d\n", calls(11));
    printf("vsum %d %d\n", vsum(5, 1, 2, 3, 4, 5), vsum(0));
    printf("dyn %d\n", dyn(50));
    printf("rec %d\n", rec(6, 1, 2, 3, 4, 5));
    printf("strs %d %s\n", strs(buf, "Hello, register World"), buf);
    printf("mixed %.4f\n", mixed(40));
    printf("ptrdiff %d\n", ptrdiff(txt + 3, txt + 40));
    printf("wrap %u\n", wrap());
    divs();
    return 0;
}

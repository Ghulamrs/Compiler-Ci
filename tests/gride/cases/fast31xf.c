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

static unsigned t_vec(void) {
    int i, k; unsigned h = 0, us; long long ls; short ss; float fs; double ds; signed char ci;
    for (k = 0; k <= N; k += (k < 10 ? 1 : 9)) {
        n = k; fill();
        for (i = 0; i < n; i++) c[i] = a[i] + b[i] * 3;
        h = mix(h, hashi(c, M)); h = mix(h, (unsigned)i);
        for (i = 0; i < n; i++) c[i] = a[i] > b[i] ? a[i] - b[i] : b[i] - a[i];
        h = mix(h, hashi(c, M));
        for (i = 0; i < n; i++) uc[i] = ua[i] > ub[i] ? ua[i] - ub[i] : ub[i] - ua[i];
        h = mix(h, hashi((int *)uc, M));
        for (i = 0; i < n; i++) uc[i] = ua[i] * ub[i];
        h = mix(h, hashi((int *)uc, M));
        for (i = 0; i < n; i++) c[i] = a[i] >> 3;
        h = mix(h, hashi(c, M));
        for (i = 0; i < n; i++) uc[i] = (ua[i] >> 3) + (ub[i] << 5);
        h = mix(h, hashi((int *)uc, M));
        for (i = 0; i < n; i++) c[i] = a[i] / 8 + b[i] % 8;
        h = mix(h, hashi(c, M));
        for (i = 0; i < n; i++) c[i] = sa[i] * sb[i];
        h = mix(h, hashi(c, M));
        for (i = 0; i < n; i++) c[i] = clampi(b[i] >> 6) + twice(a[i]);
        h = mix(h, hashi(c, M));
        us = 0; for (i = 0; i < n; i++) us += sa[i] * sb[i];
        h = mix(h, us);
        us = 0; for (i = 0; i < n; i++) us += ca[i];
        h = mix(h, us);
        us = 7; for (i = 0; i < n; i++) us += sc[i];
        h = mix(h, us);
        us = 0; for (i = 0; i < n; i++) us += ua[i] ^ ub[i];
        h = mix(h, us);
        us = 0; for (i = 0; i < n; i++) us += i;
        h = mix(h, us);
        ss = 0; for (i = 0; i < n; i++) ss += sa[i];
        h = mix(h, (unsigned)ss);
        ls = 0; for (i = 0; i < n; i++) ls += a[i];
        h = mix(h, (unsigned)ls); h = mix(h, (unsigned)(ls >> 32));
        ls = 0; for (i = 0; i < n; i++) ls += ua[i];
        h = mix(h, (unsigned)ls); h = mix(h, (unsigned)(ls >> 32));
        ls = 0; for (i = 0; i < n; i++) ls += la[i];
        h = mix(h, (unsigned)ls); h = mix(h, (unsigned)(ls >> 32));
        fs = 0.0f; for (i = 0; i < n; i++) fs += fd[i];
        h = mix(h, fbits(fs));
        fs = 0.5f; for (i = 0; i < n; i++) fs += fd[i] * fa[i];
        h = mix(h, fbits(fs));
        ds = 0.0; for (i = 0; i < n; i++) ds += fd[i];
        h = mix(h, dbits(ds));
        for (i = 0; i < n; i++) fc[i] = fa[i] * fb[i] + fa[i];
        h = mix(h, hashf(fc, M));
        for (i = 0; i < n; i++) fc[i] = fa[i] / fb[i] - fd[i];
        h = mix(h, hashf(fc, M));
        for (i = 0; i < n; i++) db[i] = da[i] * 0.5 + da[i];
        h = mix(h, hashd(db, M));
        for (i = 0; i < n; i++) db[i] = fa[i];
        h = mix(h, hashd(db, M));
        /* an element that depends on another of its own array */
        for (i = 0; i < n; i++) a[i] = a[i] + a[i];
        h = mix(h, hashi(a, M));
        for (i = 1; i < n; i++) a[i] = a[i - 1] + 1;
        h = mix(h, hashi(a, M));
        fill();
        for (i = 0; i < n; i++) a[i] = a[i + 1];
        h = mix(h, hashi(a, M));
        for (i = 0; i < n; i++) a[i + 1] = a[i];
        h = mix(h, hashi(a, M));
        fill();
        for (i = 0; i < n; i++) a[i] = b[i] + a[0];
        h = mix(h, hashi(a, M));
        for (i = 0; i < n; i++) a[i] = b[i] + a[n - 1];
        h = mix(h, hashi(a, M));
        for (i = 0; i < n; i++) a[i + 4] = a[i] ^ b[i];
        h = mix(h, hashi(a, M));
        for (i = 0; i < n; i++) fc[i + 1] = fc[i] * 0.5f;
        h = mix(h, hashf(fc, M));
        /* the same store by another name */
        for (i = 0; i < n; i++) u.w[i] = u.s.v[i];
        h = mix(h, hashi(u.w, M));
        for (i = 0; i < n; i++) u.s.v[i] = u.w[i];
        h = mix(h, hashi(u.w, M));
        for (i = 0; i < n; i++) u.s.v[i] = u.w[i] + b[i];
        h = mix(h, hashi(u.w, M));
        fill(); gp = a + 1;
        for (i = 0; i < n; i++) gp[i] = a[i];
        h = mix(h, hashi(a, M));
        for (i = 0; i < n; i++) a[i] = gp[i] + 1;
        h = mix(h, hashi(a, M));
        gp = &n;
        for (i = 0; i < n; i++) c[i] = a[i] + *gp;
        h = mix(h, hashi(c, M));
        /* a function taken in place that reads what the loop stores, or counts its calls */
        fill();
        for (i = 0; i < n; i++) c[i] = peek(b[i]);
        h = mix(h, hashi(c, M));
        for (i = 0; i < n; i++) c[i] = count(a[i]);
        h = mix(h, hashi(c, M)); h = mix(h, (unsigned)calls);
        /* other shapes of loop */
        for (i = 0; i < n; i++) c[i] = i * i - n;
        h = mix(h, hashi(c, M));
        for (i = 3; i <= n; i++) c[i] = a[i] - i;
        h = mix(h, hashi(c, M)); h = mix(h, (unsigned)i);
        for (i = n - 1; i >= 0; i--) c[i] = b[i] + i;
        h = mix(h, hashi(c, M)); h = mix(h, (unsigned)i);
        for (i = 0; i != n; i++) c[i] = a[i] & b[i];
        h = mix(h, hashi(c, M));
        for (i = 0; i < n; i += 2) c[i] = a[i] | 1;
        h = mix(h, hashi(c, M)); h = mix(h, (unsigned)i);
        for (i = 0; i < n; i += 3) c[i] = c[i] + a[i];
        h = mix(h, hashi(c, M));
        for (ci = 0; ci < n; ci++) c[ci] = a[ci] - b[ci];
        h = mix(h, hashi(c, M)); h = mix(h, (unsigned)ci);
        for (gi = 0; gi < n; gi++) c[gi] = a[gi] + gi;
        h = mix(h, hashi(c, M)); h = mix(h, (unsigned)gi);
        for (i = 0; i < n; i++) n = n;                       /* the bound is stored in the loop */
        for (i = 0; i < n; i++) c[i] = n--;
        h = mix(h, hashi(c, M)); h = mix(h, (unsigned)n); h = mix(h, (unsigned)i);
    }
    return h;
}

static int tab8[8] = { 4, 9, -3, 7, 0, 12, 5, 1 };
static int find(int key) { int i; for (i = 0; i < 8; i++) if (tab8[i] == key) return i; return -1; }

static unsigned t_short(void) {
    int i, j, x = 0, y = 0, arr[16]; unsigned h = 0; signed char q; volatile int v = 0;
    for (i = 0; i < 5; i++) { if (i == 2) continue; if (i == 4) break; x += i * 10; }
    h = mix(h, (unsigned)x); h = mix(h, (unsigned)i);
    for (i = 0; i < 6; i++) { if (i & 1) goto skip; y += i; skip: y += 100; }
    h = mix(h, (unsigned)y); h = mix(h, (unsigned)i);
    for (i = 0; i < 8; i++) { x += i; if (x > 20) i += 2; }
    h = mix(h, (unsigned)x); h = mix(h, (unsigned)i);
    for (i = 0; i < 4; i++) { int *p = &i; x += *p; (*p)++; }
    h = mix(h, (unsigned)x); h = mix(h, (unsigned)i);
    for (i = 0; i < 16; i++) arr[i] = -1;
    for (i = 0; i < 3; i++) for (j = 0; j < 3; j++) { if (j == i) continue; arr[i * 3 + j] = i * 10 + j; }
    h = mix(h, hashi(arr, 16)); h = mix(h, (unsigned)(i * 100 + j));
    for (q = 0; q < 16; q++) arr[q] += q * q;
    h = mix(h, hashi(arr, 16)); h = mix(h, (unsigned)q);
    for (i = 0; i < 4; i++) { static int st; st += i + 1; x += st; }
    h = mix(h, (unsigned)x);
    for (i = 0; i < 3; i++) switch (i) { case 0: x += 1; break; case 1: x += 5; continue; default: x += 9; }
    h = mix(h, (unsigned)x); h = mix(h, (unsigned)i);
    for (i = 10; i > 7; i--) x ^= i << 4;
    for (i = 0; i < 16; i += 5) x += i;
    h = mix(h, (unsigned)x); h = mix(h, (unsigned)i);
    for (v = 0; v < 3; v++) x++;
    h = mix(h, (unsigned)x); h = mix(h, (unsigned)v);
    for (i = 0; i < 2; i++) { char buf[8]; sprintf(buf, "%d", i * 7 + 3); x += buf[0]; }
    for (i = 0; i < 4; i++) { for (;;) { if (++x & 1) break; } }
    for (i = 0; i < 3; i++) { int w = vol(i); if (w == 1) break; x += 1000; }
    h = mix(h, (unsigned)x); h = mix(h, (unsigned)i);
    for (i = 0; i < 2; i++) { for (j = 0; j < 20; j++) { if (j == 3) goto out; x += j; } }
out:
    h = mix(h, (unsigned)x); h = mix(h, (unsigned)(i * 100 + j));
    for (i = -2; i < 14; i++) h = mix(h, (unsigned)find(i));
    for (i = 0; i < 1; i++) x += 3;
    for (i = 0; i < 0; i++) x += 5;
    for (i = 5; i < 3; i++) x += 7;
    h = mix(h, (unsigned)x); h = mix(h, (unsigned)i);
    return h;
}

struct narrow { char c; unsigned char uc; short s; unsigned short us; char tail[2]; };
struct bits { unsigned f : 3; unsigned g : 5; int k : 7; };

static unsigned t_rem(void) {
    static const int vals[] = { -17, -16, -9, -8, -7, -1, 0, 1, 7, 8, 9, 1023, 1024, 1025, 2147483647, -2147483647 - 1, -2147483647 };
    int i; unsigned h = 0; struct narrow nw; struct bits bf; char arr[6]; char *pc = arr + 2; volatile unsigned char vc;
    for (i = 0; i < (int)(sizeof vals / sizeof *vals); i++) {
        int x = vol(vals[i]); unsigned ux = (unsigned)x; long long lx = (long long)x * 3; short sx = (short)x; signed char cx = (signed char)x;
        h = mix(h, (unsigned)(x % 1)); h = mix(h, (unsigned)(x % 2)); h = mix(h, (unsigned)(x % 8)); h = mix(h, (unsigned)(x % 1024));
        h = mix(h, (unsigned)(x / 8)); h = mix(h, (unsigned)(x / 2)); h = mix(h, (unsigned)(x / 1024)); h = mix(h, (unsigned)(x % 7));
        h = mix(h, ux % 8); h = mix(h, ux / 16); h = mix(h, (unsigned)(lx % 16)); h = mix(h, (unsigned)(lx / 16)); h = mix(h, (unsigned)((lx % 4096) >> 3));
        h = mix(h, (unsigned)(sx % 4)); h = mix(h, (unsigned)(cx % 16)); h = mix(h, (unsigned)(x % 16 == 0)); h = mix(h, (unsigned)((x & 1) ? x % 4 : x % 32));
    }
    memset(&nw, 0x55, sizeof nw); memset(arr, 0x66, sizeof arr);
    nw.c = (char)0x12C; nw.uc = (unsigned char)0x3FF; nw.s = (short)0x12345; nw.us = (unsigned short)0xABCDE;
    arr[1] = 'x'; *pc = 7; pc[1] = (char)-1; vc = (unsigned char)200;
    h = mix(h, (unsigned)nw.c); h = mix(h, nw.uc); h = mix(h, (unsigned)nw.s); h = mix(h, nw.us); h = mix(h, (unsigned)nw.tail[0]); h = mix(h, (unsigned)nw.tail[1]);
    for (i = 0; i < 6; i++) h = mix(h, (unsigned)arr[i]);
    h = mix(h, vc);
    bf.f = 5; bf.g = 17; bf.k = -9; bf.f += 6; bf.g = bf.g * 3;
    h = mix(h, bf.f); h = mix(h, bf.g); h = mix(h, (unsigned)bf.k);
    return h;
}

static jmp_buf jb;
static double burn(double x, int go) {
    double p = x * 1.5, q = x + 2.0, r = x - 3.0, s = x * x, t = p + q, w = r * s, v = t - w, y = v * 0.5, z = y + p, k = z * q;
    if (go) longjmp(jb, go);
    return p + q + r + s + t + w + v + y + z + k + sqrt(s);
}
static double mixargs(int p, double q, int r, float s, double t, int w, double v) { return p + q * 2.0 + r * 4 + s * 8.0f + t * 16.0 + w * 32 + v * 64.0; }
static float halff(float f) { return f * 0.5f; }

static unsigned t_xmm(void) {
    double d1 = 1.5, d2 = 2.25, d3 = -7.0, d4 = 0.125, m = 4.0, nan, zero = vol(0), nz; double *pm = &m;
    double e1 = 1, e2 = 2, e3 = 3, e4 = 4, e5 = 5, e6 = 6, e7 = 7, e8 = 8, e9 = 9, e10 = 10, e11 = 11, e12 = 12, e13 = 13, e14 = 14;
    float f1 = 3.5f, f2 = -0.75f; volatile double vd = 9.0; int i, j = vol(3); unsigned h = 0, uu; long long ll; char text[96]; signed char sc1 = 5;
    d1 += burn(d2, 0);
    f1 += halff(f2);
    if (setjmp(jb) == 0) burn(d3, 1);
    h = mix(h, dbits(d1)); h = mix(h, dbits(d2)); h = mix(h, dbits(d3)); h = mix(h, dbits(d4)); h = mix(h, fbits(f1)); h = mix(h, fbits(f2));
    sprintf(text, "%.3f %d %.3f %d %.3f %.3f %d %.2f", d1, 3, (double)f1, 4, d2, d4, j, vd);
    for (i = 0; text[i]; i++) h = mix(h, (unsigned)text[i]);
    h = mix(h, dbits(mixargs(j, d2, 2, f2, d3, j + 1, d4)));
    e1 += burn(e2, 0); e3 *= e4; e5 -= e6 / e7; e8 = e9 * e10 + e11; e12 = e13 - e14 * e1;
    h = mix(h, dbits(e1 + e2 + e3 + e4 + e5 + e6 + e7 + e8 + e9 + e10 + e11 + e12 + e13 + e14));
    *pm += 1.0; m *= 2.0; h = mix(h, dbits(m));
    d4 = vol(-7) * 0.5; h = mix(h, (unsigned)(int)d4); h = mix(h, (unsigned)(int)(d4 - 0.4)); ll = (long long)(d2 * 4e9); h = mix(h, (unsigned)ll); h = mix(h, (unsigned)(ll >> 32));
    uu = (unsigned)(3e9 + j); h = mix(h, uu); h = mix(h, dbits((double)uu)); h = mix(h, dbits((double)(ll * -3))); h = mix(h, fbits((float)0.1)); h = mix(h, fbits((float)j / 7));
    nan = zero / zero; nz = -zero;
    h = mix(h, (unsigned)((nan == nan) + 2 * (nan < 1.0) + 4 * !(nan >= 1.0) + 8 * (nan != nan) + 16 * (nz == 0.0) + 32 * (1.0 / nz < 0.0) + 64 * (d1 > d2 ? 1 : 0)));
    for (i = 0; i < 10; i++) { d2 += sqrt((double)i) * f1; f2 = f2 * 1.25f + (float)i; if (d2 > 40.0) d2 = -d2 * 0.5; }
    h = mix(h, dbits(d2)); h = mix(h, fbits(f2));
    f1++; d3--; d3 *= j; j += d3; sc1 += 1.7; f2 = -f2; d1 = fabs(d3) + (f2 < 0 ? -f2 : f2);
    h = mix(h, fbits(f1)); h = mix(h, dbits(d3)); h = mix(h, (unsigned)j); h = mix(h, (unsigned)sc1); h = mix(h, fbits(f2)); h = mix(h, dbits(d1)); h = mix(h, dbits(vd));
    return h;
}

static int ga, gb;
static int *pa = &ga;
static int bump(int x) { ga += x; return ga; }
static int four(int p, int q, int r, int s) { return p * 1000 + q * 100 + r * 10 + s; }
static int six(int p, int q, int r, int s, int t, int w) { return p - q * 2 + r * 3 - s * 4 + t * 5 - w * 6; }

static unsigned t_opt(void) {
    int x, y, i = vol(11), j = vol(4), k = vol(3), arr[8]; int *p = &ga, *q = pa, *mid = arr + 6; long long L; unsigned uu, h = 0;
    int (*fp)(int) = bump; unsigned char cc; signed char sx; short sh;
    ga = 5; gb = 9;
    x = *p + 1; *q = 50; y = *p + 1; h = mix(h, (unsigned)(x * 1000 + y));
    x = ga * 3; bump(2); y = ga * 3; h = mix(h, (unsigned)(x * 1000 + y));
    for (x = 0; x < 8; x++) arr[x] = x * 11;
    x = arr[j] + 1; arr[j] = 9; y = arr[j] + 1; h = mix(h, (unsigned)(x * 1000 + y));
    x = arr[j] * 2; mid[-2] = 70; y = arr[j] * 2; h = mix(h, (unsigned)(x * 1000 + y));
    x = gb + i; gb = 2; y = gb + i; h = mix(h, (unsigned)(x * 1000 + y));
    x = four(i + twice(j), i / (j | 1), i << (j & 3), (i * j) + six(i, j, i + 1, j + 1, i + 2, j + 2) % 7); h = mix(h, (unsigned)x);
    x = (i + (j * (i - (j / (i | 1))))) + ((i % 5) << (j & 7)) - four(k, j, i, twice(k) + six(1, 2, 3, 4, 5, i)); h = mix(h, (unsigned)x);
    x = (i * 7) + (j / k) + (i % k) + (j << k) + (i >> (k - 2)) + fp(2) * j; h = mix(h, (unsigned)x);
    x = (i * k) + (i - fp(1)) / k + (j % k) * twice(i); h = mix(h, (unsigned)x);
    x = bump(1); y = bump(1) + x; h = mix(h, (unsigned)(x * 1000 + y));
    i = vol(-5); j = vol(3);
    L = i; h = mix(h, (unsigned)L); h = mix(h, (unsigned)(L >> 32));
    L = (long long)(i - j) * 4; h = mix(h, (unsigned)L); h = mix(h, (unsigned)(L >> 32));
    x = i + j; L = x; h = mix(h, (unsigned)(L >> 32)); h = mix(h, (unsigned)mid[x]); h = mix(h, (unsigned)mid[i + j + 1]); h = mix(h, (unsigned)*(mid + (j - 5)));
    uu = (unsigned)i; L = uu; h = mix(h, (unsigned)(L >> 32)); L = (long long)uu + i; h = mix(h, (unsigned)L); h = mix(h, (unsigned)(L >> 32));
    uu = (unsigned)(i + 7); h = mix(h, (unsigned)arr[uu]); L = (long long)i * j; L >>= 1; h = mix(h, (unsigned)L); h = mix(h, (unsigned)(L >> 32));
    cc = (unsigned char)(i * 37); x = cc + 1; sx = (signed char)(i * 37); y = sx - 1; sh = (short)(i * 30000); h = mix(h, (unsigned)x); h = mix(h, (unsigned)y); h = mix(h, (unsigned)sh);
    L = sh; L *= sx; h = mix(h, (unsigned)L); h = mix(h, (unsigned)(L >> 32)); L = cc; L -= 300; h = mix(h, (unsigned)(L >> 32));
    return h;
}

int main(void) {
    printf("vec   %08x\n", t_vec());
    printf("short %08x\n", t_short());
    printf("rem   %08x\n", t_rem());
    printf("xmm   %08x\n", t_xmm());
    printf("opt   %08x\n", t_opt());
    return 0;
}

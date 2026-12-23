/* fast31xa: float and double locals in registers (c90 after 1.30), at -O0, -O1 and -O2 on both targets, as cl /Od
   prints it. Locals live over calls and recursion, parameters in registers and on the stack, more locals than there
   are registers, every comparison with the operand in a register, in memory and a constant, NaN, minus zero,
   ++ and --, mixed float and double, a local whose address is taken, setjmp and longjmp over a frame that holds
   them, _alloca beside them, and constants written as whole numbers. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <setjmp.h>
#include <malloc.h>

static double gd[8] = { 1.5, -2.25, 3.0, 0.0, -0.0, 12345.5, 7.75, -1e-3 };
static float gf[8] = { 0.5f, 1.25f, -3.5f, 4.0f, 100.0f, -0.125f, 2.0f, 9.0f };
double gscale = 3.0;
float gbias = 0.25f;

static void show(const char *what, double v) {
    long whole = (long)v;
    long frac = (long)((v - (double)whole) * 1000.0);
    if (frac < 0) frac = -frac;
    printf("%s %ld.%03ld\n", what, whole, frac);
}

/* a callee that fills every register a caller might keep a double in */
static double churn(double a, double b) {
    double p = a + 1, q = b + 2, r = a * b, s = a - b, t = p * q, u = r + s, v = t - u, w = p / (q + 100), x = w + v, y = x * 0.5;
    int i;
    for (i = 0; i < 3; i++) { p += q; q += r; r += s; s += t; t += u; u += v; v += w; w += x; x += y; y += p; }
    return p + q + r + s + t + u + v + w + x + y;
}

static double over_calls(int n) {
    double a = 1.0, b = 2.0, c = 0.5, d = -4.0, e = 0;
    float f = 1.5f, g = 0;
    int i;
    for (i = 0; i < n; i++) {
        a += churn(b, c);
        b = b * 0.5 + (double)i;
        c -= 0.125;
        d = d / 2 - 1;
        e = a - b + c * d;
        f = f * 1.5f + (float)i;
        g += f - (float)e * 0.001f;
    }
    return a + b + c + d + e + (double)f + (double)g;
}

static double fibd(int n, double scale) {
    double here = (double)n * scale, left, right;
    if (n < 2) return here;
    left = fibd(n - 1, scale * 0.5);
    right = fibd(n - 2, scale + 1);
    return here + left - right * 0.25;
}

/* parameters: more than the registers hold, floats and whole numbers mixed */
static double many(double a, float b, int c, double d, float e, long f, double g, double h, float i, double j, double k) {
    double s = a;
    s += b; s *= 2; s -= c; s += d * e; s += (double)f; s -= g / 4; s += h; s += i; s -= j; s += k;
    a = a + j; b = b * e; j -= 1;
    return s + a + b + j;
}

static int compare(double x, double y, float u, float v) {
    int r = 0;
    double zero = 0, big = 1e10;
    if (x < y) r |= 1;
    if (x <= y) r |= 2;
    if (x > y) r |= 4;
    if (x >= y) r |= 8;
    if (x == y) r |= 16;
    if (x != y) r |= 32;
    if (x < 2.5) r |= 64;
    if (2.5 < x) r |= 128;
    if (x <= gd[2]) r |= 256;
    if (gd[2] >= y) r |= 512;
    if (u < v) r |= 1024;
    if (u >= gf[1]) r |= 2048;
    if (v != 4.0f) r |= 4096;
    if (zero == -x * 0) r |= 8192;
    if (big > x && !(x > big)) r |= 16384;
    if (gscale > x) r |= 32768;
    if (x) r |= 65536;
    if (!y) r |= 131072;
    return r;
}

static int nans(void) {
    double zero = 0, n = zero / zero, one = 1;
    int r = 0;
    if (n == n) r |= 1;
    if (n != n) r |= 2;
    if (n < one) r |= 4;
    if (n > one) r |= 8;
    if (one <= n) r |= 16;
    if (one >= n) r |= 32;
    if (!(n < one) && !(n >= one)) r |= 64;
    if (n) r |= 128;
    return r;
}

static double steps(void) {
    double d = 1.5, was;
    float f = 2.5f, fwas;
    was = d++; d++; ++d; was += d--; --d;
    fwas = f--; f--; ++f; fwas += f++;
    return d * 100 + was * 10 + (double)f + (double)fwas * 1000;
}

static double mixed(int n) {
    float f = 0; double d = 0; int i; long l = 7; unsigned u = 3000000000u; short s = -5; unsigned char c = 200;
    for (i = 0; i < n; i++) {
        f += (float)i * 0.5f;
        d += f;
        f = (float)(d * 0.25);
        d = d + l - s + c;
        l = (long)(d * 0.5);
        f += (float)u * 1e-9f;
        d -= (double)u * 1e-9;
    }
    return d + (double)f + (double)l;
}

static void bump(double *p) { *p += 1.25; }
static double addressed(void) {
    double held = 2.0, seen = 3.0, sum = 0;
    int i;
    for (i = 0; i < 4; i++) { bump(&seen); held = held * 1.5 + seen; sum += held - seen; }
    return held + seen + sum;
}

static jmp_buf jb;
static void thrower(double v, int depth) {
    double a = v + 1, b = v * 2;
    if (depth == 0) longjmp(jb, (int)(a + b));
    thrower(a + b * 0.5, depth - 1);
    gd[3] = a + b;
}
static double jumps(void) {
    double keep = 10.5, other = -2.5;
    volatile double safe = 4.0;
    int got;
    keep = keep * 2 + other;
    got = setjmp(jb);
    if (got == 0) { safe = safe + keep; thrower(1.5, 3); }
    return (double)got + safe + keep * 0 + other * 0;
}
/* the caller of the function that calls setjmp keeps its own doubles across the jump */
static double round_jump(void) {
    double a = 1.25, b = 2.5, c = 3.75, d = 5.0, e = 6.25, f = 7.5, g = 8.75, h = 10.0, i = 11.25;
    double j = jumps();
    return a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 + g * 7 + h * 8 + i * 9 + j;
}

static double with_alloca(int n) {
    double sum = 0, w = 0.5;
    int i;
    double *v = (double *)_alloca((size_t)n * sizeof(double));
    for (i = 0; i < n; i++) v[i] = (double)i * w;
    for (i = 0; i < n; i++) { sum += v[i] * w; w += 0.25; }
    return sum + w;
}

static double halve(double x) { return x * 0.5; }
static float mixf(float a, float b) { return a * b - a; }
static double poly(double x) { return ((2 * x - 3) * x + 0.5) * x - 1; }
static double leafs(void) {
    double s = 0; float t = 1;
    int i;
    for (i = 1; i < 9; i++) { s += halve(gd[i & 7]) + poly((double)i * 0.25); t = mixf(t, gf[i & 7]) + 1; s -= (double)t * 0.001; }
    return s + (double)t;
}

static double roots_and_signs(void) {
    double s = 0, x; float y = -2.5f;
    int i;
    for (i = 0; i < 8; i++) { x = gd[i]; s += sqrt(fabs(x)) - fabs(x - 1) + -x * 0.001; y = -y * 0.5f; s += (double)y; }
    x = -0.0;
    s += 1 / x < 0 ? 100 : 200;
    x = -x;
    s += 1 / x < 0 ? 1000 : 2000;
    return s;
}

struct pair { double a; float b; int n; };
static struct pair fold(struct pair p, double k) {
    double a = p.a; float b = p.b;
    int i;
    for (i = 0; i < p.n; i++) { a = a * k + (double)b; b = b + (float)a * 0.01f; }
    p.a = a; p.b = b; p.n = (int)(a + (double)b);
    return p;
}

static double globals(void) {
    double s = 0;
    int i, j;
    for (i = 0; i < 8; i++) { gd[i] = gd[i] * gscale + (double)gf[i]; gf[i] = gf[i] * gbias + (float)i; }
    for (j = 0; j < 3; j++) for (i = 0; i < 8; i++) s += gd[i] * (double)gf[(i + j) & 7];
    gscale = s * 1e-12;
    return s * 0.001;
}

int main(void) {
    struct pair p;
    show("over_calls", over_calls(5));
    show("fibd", fibd(12, 1.5));
    show("many", many(1.5, 2.5f, 3, 4.5, 5.5f, 6L, 7.5, 8.5, 9.5f, 10.5, 11.5));
    printf("compare %d %d %d %d\n", compare(1.5, 2.5, 0.5f, 4.0f), compare(2.5, 2.5, 4.0f, 1.0f), compare(3.5, -1.0, 1.25f, 1.25f), compare(0.0, 0.0, -1.0f, -2.0f));
    printf("nans %d\n", nans());
    show("steps", steps());
    show("mixed", mixed(6));
    show("addressed", addressed());
    show("jumps", jumps());
    show("round_jump", round_jump());
    show("with_alloca", with_alloca(9));
    show("leafs", leafs());
    show("roots_and_signs", roots_and_signs());
    p.a = 1.5; p.b = 0.5f; p.n = 6;
    p = fold(p, 1.25);
    show("fold.a", p.a); show("fold.b", (double)p.b); printf("fold.n %d\n", p.n);
    show("globals", globals());
    show("gd3", gd[3]);
    return 0;
}

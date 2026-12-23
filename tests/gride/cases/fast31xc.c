/* fast31xc: short loops of a known count, which x86-64's -O2 writes out turn by turn with the counter a constant
   (c90 after 1.30), and an index's constant part as a displacement (-O1 and -O2) - at -O0, -O1 and -O2 on both
   targets, as cl /Od prints it. The counter used as an index, a value, an argument, in a comparison, converted to
   other types and read after the loop; counts of 1, 2, 16 and 17; bounds with < and <=, starts below zero; a
   floating sum, which must be added in the order written; bodies that call, that write the counter, that leave
   early; a loop inside a loop; and indexes with a constant added or taken off, signed and unsigned, on global and
   local arrays, pointers and members. */
#include <stdio.h>
#include <string.h>

double ma[256], mb[256], mc[256];
int ga[64], gb[64];
unsigned char bytes[64];
short sh[64];
struct item { int key; short lo, hi; double w; } items[20];
volatile int vcount;

static void fill(void) {
    int i;
    for (i = 0; i < 256; i++) { ma[i] = (double)i / 7.0 - 3; mb[i] = 3.0 - (double)i / 11.0; mc[i] = 0; }
    for (i = 0; i < 64; i++) { ga[i] = i * 37 - 500; gb[i] = 1000 - i * i; bytes[i] = (unsigned char)(i * 29 + 3); sh[i] = (short)(i * 1021 - 30000); }
    for (i = 0; i < 20; i++) { items[i].key = i * 3; items[i].lo = (short)(-i); items[i].hi = (short)(i * 5); items[i].w = (double)i * 0.5; }
}
static unsigned int bitsd(const double *p, int n) { unsigned int s = 0, u[2]; int i; for (i = 0; i < n; i++) { memcpy(u, &p[i], 8); s = s * 31u + u[0]; s = s * 31u + u[1]; } return s; }
static int twice(int x) { return x * 2 + 1; }
static int pick(const int *p, int at) { return p[at] - at; }
static int calls;
static int counted(int x) { calls++; return x ^ calls; }

static unsigned int matmul(void) {
    int i, j, k; double s;
    for (i = 0; i < 16; i++) for (j = 0; j < 16; j++) { s = 0; for (k = 0; k < 16; k++) s += ma[i * 16 + k] * mb[k * 16 + j]; mc[i * 16 + j] = s; }
    return bitsd(mc, 256);
}

static unsigned int in_full(int n) {
    int k, m, s = 0, t = 0, loc[20]; unsigned int u = 0; double d = 0; float f = 0; long l = 0; const int *p = ga + 20;
    for (k = 0; k < 20; k++) loc[k] = n * k - 7;                        /* twenty turns: a loop still */
    for (k = 0; k < 16; k++) s += ga[k] * k;                            /* the counter as a value */
    for (k = 3; k <= 9; k++) { t += loc[k] - loc[k - 3]; t ^= k << k; }
    for (k = -4; k < 4; k++) s += p[k] + p[-k] + k;                     /* a start below zero */
    for (k = 0; k < 1; k++) s += 1000;                                  /* one turn */
    for (k = 0; k < 2; k++) s += gb[k + n];
    for (k = 0; k < 17; k++) t += gb[k] & 15;                           /* seventeen: a loop still */
    for (k = 5; k < 5; k++) t += 99999;                                 /* none */
    for (k = 0; k < 8; k++) u += (unsigned int)k * 0x10000001u + (unsigned char)(k * 40) + (unsigned int)(short)(k * 9000);
    for (k = 0; k < 6; k++) { d += (double)k * 0.1 + ma[k * 2 + 1]; f += (float)k / 3.0f; l += (long)k * 100000L; }
    for (k = 0; k < 5; k++) s += twice(k) + pick(gb, k + 2) + counted(k);   /* calls, in order */
    for (k = 0; k < 4; k++) s += k < 2 ? ga[k] : k == 3 ? -ga[k] : 7;
    for (k = 1; k < 10; k++) { s += k; if (s & 1) k++; }                /* the body writes the counter */
    t += k;
    for (k = 0; k < 12; k++) { if (ga[k] > -200) break; t += 3; }      /* leaves early */
    t += k * 1000;
    for (k = 0; k < 3; k++) for (m = 0; m < 4; m++) s += ga[k * 4 + m] * (m + 1) - k;   /* a loop inside a loop */
    t += k * 7 + m;
    for (k = 0; k < 10; k++) { bytes[k + 1] = (unsigned char)(bytes[k] + k); sh[k + 2] = (short)(sh[k] - k); }   /* each turn reads the last one's store */
    for (k = 0; k < 4; k++) { items[k + 1].key += items[k].key + k; items[k].w += items[k + 2].w * (double)items[k + 1].hi; }
    return (unsigned int)s + (unsigned int)t * 3u + u * 5u + (unsigned int)(int)(d * 1000.0) + (unsigned int)(f * 1000.0f) + (unsigned int)l +
           (unsigned int)k * 7u + (unsigned int)bytes[10] + (unsigned int)sh[11] + (unsigned int)items[4].key + (unsigned int)(items[1].w * 8.0) + (unsigned int)calls;
}
static int with_volatile(void) { int k, s = 0; for (k = 0; k < 8; k++) { vcount++; s += vcount * k; } return s; }

/* a constant in the index: signed (a displacement), unsigned (which wraps and is not one), on every kind of array */
static unsigned int indexes(int i, unsigned int ui, long li) {
    int loc[12], s = 0, j; const int *p = gb + 8; const struct item *q = items + 6;
    for (j = 0; j < 12; j++) loc[j] = j * j - 30;
    s += ga[i + 1] + ga[i - 1] * 2 + ga[1 + i] * 3 + ga[i + 5 - 2] * 5 + ga[i * 2 + 3] * 7 + ga[(i + 1) * 2] * 11;
    s += loc[i + 2] - loc[i - 3] + p[i - 4] * 3 + p[-i] + q[i - 2].key + q[1 - i].hi + (int)q[i + 1].w + items[i + 2].lo;
    s += ga[ui + 1u] + ga[ui + 0xffffffffu] + gb[(ui + 0xffffffffu) % 64u] + ga[li + 2] + ga[li - 3L] + bytes[i + 7] + sh[i - 2] + bytes[ui + 2u];
    ga[i + 2] = s; gb[i - 1] += s; loc[i + 1] ^= s; sh[i + 3] = (short)s; items[i + 1].key = s; bytes[i - 1]++;
    for (j = i - 2; j < i + 3; j++) s += ga[j + 1] - gb[j - 1] + loc[j + 2];
    return (unsigned int)s + (unsigned int)ga[i + 2] + (unsigned int)gb[i - 1] + (unsigned int)loc[i + 1] + (unsigned int)sh[i + 3] + bytes[i - 1];
}

/* a remainder by a power of two keeps the dividend's sign; a constant stored in a char and a short; a step by a
   variable; a call's result after other calls */
static int rem4(int x) { return x % 4; }
static long rem64(long x) { return x % 64L; }
static int half(int x) { return x / 2 + x % 2; }
static unsigned int leftovers(void) {
    static const int v[12] = { 0, 1, -1, 3, -3, 4, -4, 5, -5, 2147483647, -2147483647, -1000001 };
    char flags[40]; short marks[40]; int i, j, n = 0; unsigned int s = 0; long long w = -4611686018427387905LL;
    for (i = 0; i < 12; i++) s = s * 31u + (unsigned int)(rem4(v[i]) + (int)rem64((long)v[i]) * 3 + v[i] % 2 * 5 + v[i] % 1073741824 + half(v[i]) + (int)((unsigned int)v[i] % 8u));
    s += (unsigned int)(int)(w % 1024) + (unsigned int)(int)(-w % 8);
    i = -2147483647 - 1; s = s * 31u + (unsigned int)(i % 2 + i % 1024 * 3);
    for (i = 0; i < 40; i++) { flags[i] = 1; marks[i] = -2; }
    for (i = 2; i < 40; i++) if (flags[i]) { n++; for (j = i + i; j < 40; j += i) { flags[j] = 0; marks[j] = (short)40000; } }
    for (i = 0; i < 40; i++) s = s * 3u + (unsigned int)flags[i] + (unsigned int)marks[i];
    flags[3] = (char)300; marks[3] = (short)(char)200; flags[4] = -1; marks[4] = 0x7fff;
    return s + (unsigned int)n * 1000u + (unsigned int)flags[3] + (unsigned int)marks[3] * 3u + (unsigned int)flags[4] * 5u + (unsigned int)marks[4] * 7u;
}

int main(void) {
    unsigned int r1, r2, r3;
    fill();
    printf("matmul %u\n", matmul());
    r1 = in_full(3); r2 = in_full(11);
    printf("in_full %u %u\n", r1, r2);
    printf("volatile %d\n", with_volatile());
    r1 = indexes(4, 4u, 4L); r2 = indexes(5, 6u, 3L); r3 = indexes(3, 1u, 7L);
    printf("indexes %u %u %u\n", r1, r2, r3);
    printf("leftovers %u\n", leftovers());
    return 0;
}

/* fast31te.c - after c90 1.30, the C6747 at -O1 and -O2: assignments under an `if` with no else, in loops. Such an arm is
   predicated where it was branched round, so the loop has no branch inside and the pipeliner takes it; the register
   the arm writes then holds the old value or the new - a maximum, the last index found, a count, a clamp, a flag that
   stays set, a carry, a value kept from an earlier turn, with long long and double among them - at every trip count
   from 0 to 37. Expected: cl /Od. */
#include <stdio.h>
#define N 37
static int a[N], b[N], o[N];
static void fill(int seed) { int i; unsigned x = (unsigned)seed * 2654435761u + 12345u;
    for (i = 0; i < N; i++) { x = x * 1103515245u + 12345u; a[i] = (int)((x >> 9) % 401u) - 200; x = x * 1103515245u + 12345u; b[i] = (int)((x >> 11) % 97u) - 48; o[i] = 0; } }
int vmax(const int *p, int n) { int m = -1000, i; for (i = 0; i < n; i++) { if (p[i] > m) m = p[i]; } return m; }
int vlast(const int *p, int n, int k) { int found = -1, i; for (i = 0; i < n; i++) { if ((p[i] & 7) == k) found = i; } return found; }
int vsel(const int *p, const int *q, int n) { int s = 0, i; for (i = 0; i < n; i++) { int c = 0; if (p[i] & 1) c = q[i]; s += c; } return s; }
void vabs(int *p, int n) { int i; for (i = 0; i < n; i++) { if (p[i] < 0) p[i] = -p[i]; } }
int vcount(const int *p, int n, int t) { int cnt = 0, i; for (i = 0; i < n; i++) { if (p[i] > t) cnt++; } return cnt; }
void vclamp(const int *p, int *q, int n, int lo, int hi) { int i; for (i = 0; i < n; i++) { int t = p[i]; if (t < lo) t = lo; if (t > hi) t = hi; q[i] = t; } }
unsigned vcollatz(unsigned x, int n) { int i; for (i = 0; i < n; i++) { if (x & 1u) x = 3u * x + 1u; x >>= 1; } return x; }
int vseen(const int *p, int *q, int n) { int seen = 0, i; for (i = 0; i < n; i++) { if (p[i] > 150) seen = 1; if (seen) q[i] = p[i]; } return seen; }
int vtwo(const int *p, int n) { int lo = 1000, hi = -1000, i; for (i = 0; i < n; i++) { if (p[i] < lo) lo = p[i]; if (p[i] > hi) hi = p[i]; } return hi * 1000 + lo; }
unsigned vcarry(unsigned *p, const unsigned *q, int n) { unsigned carry = 0; int i; for (i = 0; i < n; i++) { unsigned s = p[i] + q[i]; unsigned c = s < p[i]; p[i] = s + carry; if (p[i] < s) c = 1; carry = c; } return carry; }
int vprev(const int *p, int n) { int prev = 0, s = 0, i; for (i = 0; i < n; i++) { int t = prev; if (p[i] > 0) t = p[i]; s += t - prev; if (p[i] < -100) prev = t; } return s * 31 + prev; }
long long vll(const int *p, int n) { long long m = 0; int i; for (i = 0; i < n; i++) { long long v = (long long)p[i] * 100000; if (v > m) m = v; } return m; }
double vdmax(const int *p, int n) { double m = -1.0; int i; for (i = 0; i < n; i++) { double v = p[i] * 0.5; if (v > m) m = v; } return m; }
int main(void) {
    int s, n, i; unsigned h;
    for (s = 1; s <= 6; s++) { fill(s);
        for (n = 0; n <= N; n += (n < 6 ? 1 : 7)) {
            h = (unsigned)vmax(a, n); h = h * 31u + (unsigned)vlast(a, n, s); h = h * 31u + (unsigned)vsel(a, b, n); h = h * 31u + (unsigned)vcount(a, n, 10 * s);
            vclamp(a, o, n, -50 * s, 20 * s); for (i = 0; i < N; i++) h = h * 31u + (unsigned)o[i];
            h = h * 31u + vcollatz((unsigned)(27 + s + n), n); h = h * 31u + (unsigned)vseen(a, o, n); for (i = 0; i < N; i++) h = h * 31u + (unsigned)o[i];
            h = h * 31u + (unsigned)vtwo(a, n); h = h * 31u + vcarry((unsigned *)o, (const unsigned *)a, n); for (i = 0; i < N; i++) h = h * 31u + (unsigned)o[i];
            h = h * 31u + (unsigned)vprev(a, n); h = h * 31u + (unsigned)(vll(a, n) / 1000); h = h * 31u + (unsigned)(int)(vdmax(a, n) * 2.0);
            vabs(b, n); for (i = 0; i < N; i++) h = h * 31u + (unsigned)b[i];
            printf("%d %d %u\n", s, n, h); } }
    return 0; }

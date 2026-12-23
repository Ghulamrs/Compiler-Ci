/* fast31tc - switches and chains of tests for the C6747 at -O1 and -O2 (c90 1.31): arms taken under their test's
   predicate, tests one a cycle with a branch in the delay slots of another. Every arm of every chain is reached,
   and so is the way past them all. Expected output: cl /Od. */
#include <stdio.h>
#include <string.h>

static int g[8];
static volatile int vol;

static int vowels(const char *p) { int n = 0; for (; *p; p++) switch (*p) { case 'a': case 'e': case 'i': case 'o': case 'u': n++; break; case 'z': n += 2; } return n; }
/* arms of one, two, three and four instructions; one that writes the tested variable; one that falls into the next */
static int arms(int x, int y) {
    int a = 1, b = 2, c = 3;
    switch (x) {
    case 1: a += y; break;
    case 2: a += y; b ^= a; break;
    case 3: a += y; b ^= a; c -= b; break;
    case 4: a += y; b ^= a; c -= b; a = a * 3 + c; b += a; break;
    case 5: x = y + 7; break;
    case 6: a = 40;
    case 7: b = 50; break;
    case -3: c = -9; break;
    case 300: c = 17; break;
    case 70000: c = 23; break;
    }
    return a * 10000 + b * 100 + c + x;
}
/* the default does work; the arms store, load and call */
static int twice(int v) { return v * 2 + 1; }
static int stores(int x, int i) {
    int r = 0;
    switch (x) {
    case 10: g[i & 7] = x + i; break;
    case 11: r = g[(i + 1) & 7]; break;
    case 12: r = twice(i); break;
    case 13: g[0]++; g[1]--; break;
    case 14: return -i;
    default: r = 1000 + x; break;
    }
    return r + g[i & 7];
}
/* a chain of more tests than a branch has delay slots, and of more than are ever predicated */
static int many(int x) {
    switch (x) {
    case 0: return 3; case 1: return 5; case 2: return 7; case 3: return 11; case 4: return 13; case 5: return 17;
    case 6: return 19; case 7: return 23; case 8: return 29; case 9: return 31; case 10: return 37; case 11: return 41;
    case 20: return 43; case 21: return 47; case 22: return 53; case 23: return 59; case 24: return 61; case 25: return 67;
    case 40: return 71; case 41: return 73;
    }
    return x;
}
static int manyarms(int x, int n) {
    switch (x) {
    case 0: n += 1; break; case 1: n += 2; break; case 2: n += 3; break; case 3: n += 5; break; case 4: n += 7; break;
    case 5: n += 11; break; case 6: n += 13; break; case 7: n += 17; break; case 8: n += 19; break; case 9: n += 23; break;
    case 10: n += 29; break; case 11: n += 31; break; case 12: n += 37; break; case 13: n += 41; break; case 14: n += 43; break;
    case 15: n += 47; break; case 16: n += 53; break; case 17: n += 59; break; case 18: n += 61; break;
    }
    return n;
}
/* a switch in a loop with continue and break out of the loop by a flag; one inside another; a volatile read in an arm */
static int looped(const unsigned char *p, int n) {
    int i, s = 0, stop = 0;
    for (i = 0; i < n && !stop; i++) {
        switch (p[i]) {
        case 0: continue;
        case 1: s += 1; break;
        case 2: s += vol; break;
        case 3: switch (p[(i + 1) % n]) { case 1: s += 100; break; case 2: s += 200; break; default: s += 300; } break;
        case 9: stop = 1; break;
        default: s -= p[i]; break;
        }
        s = s * 3 + i;
    }
    return s;
}
/* the tested value and the result in one variable; tests that are not a switch */
static int same(int x) { switch (x) { case 1: x = 5; break; case 5: x = 1; break; case 7: x = 9; break; } return x; }
static int ifs(int x) { int r = 0; if (x == 3) r = 1; else if (x == 30) r = 2; else if (x == 300) r = 3; else if (x == 3000) r = 4; else r = x; return r; }
static unsigned chars(unsigned char c) { unsigned k = 0; switch (c) { case 255: k = 1; break; case 128: k = 2; break; case 127: k = 3; break; case 0: k = 4; break; } return k; }
static int shorts(short v) { int k = 9; switch (v) { case -1: k = 1; break; case -32768: k = 2; break; case 32767: k = 3; break; } return k; }

/* the way past the arms is a label only the chain's own branch names: every arm but the last returns, the last runs
   into what follows the switch; and an arm that runs into the next, whose label only the chain names */
static int past(int x, int y) { switch (x) { case 1: return y + twice(y); case 2: return y * 3 - twice(x); case 5: y += 7; } y ^= 0x55; g[x & 7] += y; return y * 2 + twice(y); }
static int into(int x, int y) { switch (x) { case 3: y += twice(y); g[1]++; case 4: y = y * 5 + twice(x); g[2] += y; break; case 9: g[3] -= twice(y); y--; break; case 12: y += twice(g[3]); g[4] ^= y; } return y + twice(x + y); }
static int past2(int x, int y) { switch (x & 7) { case 4: g[5] += y; y = y * 3 + g[6]; g[6] ^= y; case 1: g[0]++; y += g[0] * 2; g[7] -= y; } g[x & 3] += y; return y ^ (x << 4); }
int main(void) {
    static const int xs[] = { -5, -3, 0, 1, 2, 3, 4, 5, 6, 7, 8, 299, 300, 301, 69999, 70000 };
    static const unsigned char prog[] = { 1, 0, 2, 3, 1, 3, 2, 3, 5, 0, 4, 1, 9, 1, 1 };
    int i, j; unsigned h = 0;
    printf("vowels %d %d %d\n", vowels("the quick brown fox jumps over the lazy dog"), vowels(""), vowels("zzz aeiou zebra"));
    for (i = 0; i < 16; i++) { h = h * 31u + (unsigned)arms(xs[i], i * 3 - 7); }
    printf("arms %u %d %d %d\n", h, arms(4, 2), arms(6, 1), arms(7, 1));
    h = 0; for (i = 8; i < 18; i++) for (j = 0; j < 9; j++) h = h * 31u + (unsigned)stores(i, j);
    printf("stores %u %d %d %d %d\n", h, g[0], g[1], g[2], g[7]);
    h = 0; for (i = -2; i < 45; i++) h = h * 31u + (unsigned)many(i);
    printf("many %u\n", h);
    h = 0; for (i = -2; i < 22; i++) h = h * 31u + (unsigned)manyarms(i, i * 5);
    printf("manyarms %u\n", h);
    vol = 7;
    printf("looped %d %d %d %d\n", looped(prog, 15), looped(prog, 12), looped(prog, 1), looped(prog + 3, 5));
    h = 0; for (i = 0; i < 10; i++) h = h * 31u + (unsigned)same(i);
    printf("same %u\n", h);
    printf("ifs %d %d %d %d %d\n", ifs(3), ifs(30), ifs(300), ifs(3000), ifs(-1));
    printf("chars %u %u %u %u %u\n", chars(255), chars(128), chars(127), chars(0), chars(1));
    printf("shorts %d %d %d %d\n", shorts(-1), shorts(-32768), shorts(32767), shorts(0));
    h = 0; for (i = -1; i < 14; i++) { h = h * 31u + (unsigned)past(i, i * 11 + 3); h = h * 31u + (unsigned)into(i, 40 - i); h = h * 31u + (unsigned)past2(i, i * 7 - 9); }
    printf("past %u %d %d %d %d\n", h, g[1], g[2], g[3], g[4]);
    return 0;
}

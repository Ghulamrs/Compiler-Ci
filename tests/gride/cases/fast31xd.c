/* fast31xd: values that wait in a spare register while the rest of an expression is worked out, extensions after
   32-bit operations, and the registers a call reads and leaves (c90 x86-64, -O1 and -O2). Expected: cl /Od. */
#include <stdio.h>

typedef unsigned int u32;
typedef unsigned long long u64;

static u32 table[256];
static unsigned char bytes[64];
static int ia[16];

static void fill(void) {
    int i, k; u32 c;
    for (i = 0; i < 256; i++) { c = (u32)i; for (k = 0; k < 8; k++) c = (c & 1u) ? 0xedb88320u ^ (c >> 1) : c >> 1; table[i] = c; }
    for (i = 0; i < 64; i++) bytes[i] = (unsigned char)(i * 37 + 11);
    for (i = 0; i < 16; i++) ia[i] = i * 1000003 - 7000000;
}

/* both sides of the operator want the accumulator and the scratch register */
static u32 crc(void) { u32 c = 0xffffffffu; int i; for (i = 0; i < 64; i++) c = table[(c ^ bytes[i]) & 0xff] ^ (c >> 8); return ~c; }

/* more values waiting at once than there are spare registers */
static u32 deep(u32 a, u32 b, int i) {
    return (table[(a ^ bytes[i]) & 255] ^ (a >> 3)) + ((table[(b + bytes[i + 1]) & 255] - (b >> 5)) ^ ((table[(a * b) & 255] | (a >> 7)) +
           ((table[(a - b) & 255] & (b >> 9)) ^ (table[(a ^ b) & 255] + (a >> 11)))));
}

/* 64 and 32 bits mixed; a division (rax and rdx) and a shift by a variable (rcx) on the side that is worked out
   while the other waits */
static u64 mixed(u64 x, u32 y, int n) {
    return ((x >> n) + table[y & 255]) * ((u64)(y >> 4) + (x % 1000u)) - (((u64)table[(y >> 8) & 255] << (n & 7)) ^ (x / (y | 1u)));
}

/* an unsigned result made wider: the upper half is zero after a 32-bit operation - and after a call it is whatever
   the function called left there */
static u32 down(u32 x, int n) { return n == 0 ? x : down(x * 3u + 1u, n - 1); }
static int sdown(int x, int n) { return n == 0 ? x : sdown(x - 3, n - 1); }
static u64 widen(u32 x) {
    u64 a = (u64)(x >> 8) + (u64)(x & 0xffffu) + (u64)(x & 0x80000000u);
    u64 b = (u64)down(x >> 1, 3) + (u64)down(x, 2) * 3u;
    long long c = (long long)sdown((int)(x & 0x7fffffffu), 2) + (long long)(int)(x >> 31) - (long long)sdown(-(int)(x & 255u), 1);
    return a ^ b ^ (u64)c;
}

/* arguments worked out in the accumulator; a result that waits across the next call */
static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
static int sum3(int a, int b, int c) { return a < 0 ? b - c : sum3(a - 1, b + c, c ^ a) + a; }
static long calls(int n) { return (long)fib(n) * 3L + (long)sum3(n & 7, fib(n - 3) + ia[n & 15], ia[(n + 1) & 15] / 4) - (long)fib(n - 5) % 7L; }

int main(void) {
    u32 r1, r2; u64 r3, r4; long r5; int i;
    fill();
    r1 = crc();
    r2 = 0; for (i = 0; i < 60; i++) r2 = r2 * 31u + deep(table[i], table[255 - i], i);
    r3 = 0; for (i = 0; i < 40; i++) r3 = r3 * 1099511628211ULL + mixed(((u64)table[i] << 20) | table[i + 9], table[i + 100], i);
    r4 = 0; for (i = 0; i < 40; i++) r4 = r4 * 31u + widen(table[i * 5]);
    r5 = 0; for (i = 6; i < 20; i++) r5 += calls(i);
    printf("crc %u\n", r1);
    printf("deep %u\n", r2);
    printf("mixed %u %u\n", (u32)(r3 >> 32), (u32)r3);
    printf("widen %u %u\n", (u32)(r4 >> 32), (u32)r4);
    printf("calls %ld\n", r5);
    printf("%d %.2f %u %s\n", fib(10), 1.5, r1 & 255u, "end");
    return 0;
}

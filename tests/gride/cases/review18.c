/* review18: what the full-scale audit of 2026-12-16 found in c90 1.18 (fixed in 1.19), both on the C6747 only.
   1. A long long or double assigned to an element whose address is worked out with a double or a long long
      kept the value's low word alone: `da[gd > 1.0 ? 1 : 0] = 2.5` stored 1e+19. `+=` too, which is an assignment.
   2. A C name that is a register's name - a4, B3, b15, A0 - was read by asm6x as the register: B3(41) gave 41.
      It is written ||B3||, TI's escape, as cl6x writes it. */
#include <stdio.h>
long long a[8]; double da[8]; double gd = 1e19; long long gl = 0x1234567800000001LL; int gi = 3;
struct S { long long l; double d; } s[4], *ps = s;
static void show(const char *n, long long v) { printf("%s %08x%08x\n", n, (unsigned)(v >> 32), (unsigned)v); }
static int idx(void) { double t = gd * 2.0; return t > 1.0 ? 1 : 0; }
static int idl(void) { long long t = gl * 3; return t != 0 ? 2 : 0; }

int B3(int x) { return x + 1; }
int a4 = 5; int b15 = 7; static int A0 = 3; int b31[2] = { 10, 20 };
int a10(int x) { return x * 2 + a4 + b15 + A0 + b31[1]; }
static int call(int (*f)(int), int v) { return f(v); }

int main(void) {
    long long *p = a;
    a[gl > 5 ? 2 : 0] = -7;          show("A", a[2]);
    da[gd > 1.0 ? 1 : 0] = 2.5;      printf("B %g\n", da[1]);
    da[gl > 5 ? 2 : 0] = 1.0 / 3;    printf("C %.15g\n", da[2]);
    a[idx()] = 11;                   show("D", a[1]);
    a[idl()] = gl;                   show("E", a[2]);
    a[gd > 1.0 ? 3 : 0] = gl + 1;    show("F", a[3]);
    a[gd > 1.0 ? 3 : 0] += 5;        show("G", a[3]);
    s[gd > 1.0 ? 2 : 0].d = 0.1;     printf("H %.15g\n", s[2].d);
    *(p + (gd > 1.0 ? 4 : 0)) = 15;  show("I", a[4]);
    ps[gl > 5 ? 3 : 0].l = gi;       show("J", s[3].l);
    printf("K %d %d %d %d\n", B3(41), a10(1), call(B3, 1), call(a10, 0));
    return 0;
}

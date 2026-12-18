/* c90 1.25's three warnings (the mending plan's WP2.12): what looks like them and is not - none of these may get a
   warning (run-c90.ps1, warnings25). The program prints what cl's does. */
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>

static jmp_buf jb;

/* (1) no path reaches the end */
int f2(int x) { if (x) return 1; else return 2; }
int f3(int x) { for (;;) { if (x) return 1; } }
int f4(int x) { while (1) { x++; if (x > 5) return x; } }
int f5(int x) { if (x) return 1; exit(0); }
int f6(int x) { if (x) return 1; abort(); }
int f7(int x) { switch (x) { case 1: return 1; default: return 2; } }
int f10(int x) { do { return x; } while (0); }
int f11(int x) { again: if (x--) goto again; return 0; }
int f12(int x) { goto out; out: return x; }
int f14(int x) { for (;;) { switch (x) { case 1: break; default: return x; } x = 2; } }
int f15(int x) { for (;;) { if (x) { x = 0; continue; } return 2; } }
int f20(int x) { if (x) return 1; longjmp(jb, 1); }
int f21(int x) { if (x) return 1; else { for (;;) ; } }
int f22(int x) { switch (x) { default: return 0; } }
int f23(int x) { while (1) { if (x) return 4; x = 1; } }
int f24(int x) { do { if (x) return 5; x = 1; } while (1); }
void v1(int *p) { *p = 7; }
static f25(int x) { x++; }      /* C90's implicit int: TI's cl6x and gcc say nothing of it either */
int main(void)                  /* main's end returns 0 */
{
    int a = 1, b = 2, v = 0;
    /* (2) an assignment the condition does not take alone, or in parentheses of its own */
    if ((a = b)) a++;
    if ((a = b) != 0) a++;
    if (a == b) a++;
    if (a += b) a++;
    if (!(a = b)) a++;
    if (a && (b = 3)) a++;
    while ((a = a - 1) > 0) v++;
    for (a = 0; (a = a + 1) < 4; ) v++;
    {
        /* (3) constants that fit, in one signedness or the other, or that a cast narrows */
        char c2 = 255;
        unsigned char c5 = -1;
        signed char c6 = (signed char)200;
        char c7 = 'a', c8 = '\xff', c9 = (char)1000;
        unsigned short s2 = 65535;
        short s4 = -32768;
        static char t[4] = { -128, 127, 255, 'z' };
        long big = 2147483647;
        v1(&v);
        printf("%d %d %d %d %d %d %d %d\n", f2(0), f3(1), f4(0), f5(1), f6(1), f7(3), f10(8), f11(3));
        printf("%d %d %d %d %d %d %d %d\n", f12(9), f14(5), f15(1), f20(1), f21(1), f22(0), f23(0), f24(0));
        f25(1);
        printf("%d %d %d\n", a, b, v);
        printf("%d %d %d %d %d %d %d %d %d %d %ld\n", c2, c5, c6, c7, c8, c9, s2, s4, t[0], t[2], big);
    }
}

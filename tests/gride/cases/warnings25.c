/* c90 1.25's three warnings (the full-scale audit of 2026-12-16, C21; the mending plan's WP2.12). Each line marked
   "warns" must get its warning, and no other line any (run-c90.ps1, warnings25); the program prints what cl's does.
   TI's cl6x 8.3.13 and 8.5.0 warn on the same functions for (1) ("missing return statement at end of non-void
   function"; 8.2.2 also on one that ends in exit or abort) and on the same initialisers for (3) ("integer conversion
   resulted in truncation"; they also say "a change of sign" for 255 into char or -1 into unsigned char, which c90
   does not). For (2) they say 'use of "=" where "==" may have been intended' only when the value assigned is a
   constant, and through parentheses too; c90 warns as gcc and clang do, and a second pair of parentheses silences it. */
#include <stdio.h>

/* (1) control can reach the end of a function that returns a value */
int f1(int x) { if (x > 0) return 1; }                                  /* warns */
int f8(int x) { switch (x) { case 1: return 1; } }                      /* warns */
int f9(int x) { while (1) { if (x) break; } }                           /* warns */
int f13(int x) { if (x) { return 1; } }                                 /* warns */
int f16(int x) { do { if (x) break; return 1; } while (1); }            /* warns */
int f17(int x) { x++; }                                                 /* warns */
int f18(int x) { if (x) return 1; L: x++; }                             /* warns */
int f19(int x) { for (;;) { if (x) goto out; return 3; } out: x++; }    /* warns */

/* (2) a plain '=' as the condition of an if, while, do or for */
int g(int a, int b)
{
    if (a = b) a++;                                                     /* warns */
    while (a = b - 2) a--;                                              /* warns */
    do a++; while (a = 0);                                              /* warns */
    for (; a = b; ) break;                                              /* warns */
    if (a = b = 2) a++;                                                 /* warns */
    return a;
}

/* (3) an integer constant an initialiser gives an object that cannot hold it */
char c1 = 1000;                                                         /* warns */
char c3 = -129;                                                         /* warns */
unsigned char c4 = 256;                                                 /* warns */
short s1 = 70000;                                                       /* warns */
char arr[3] = { 1, 300, 'x' };                                          /* warns */
struct S { char c; short s; } st = { 500, 1 };                          /* warns */
unsigned short s3 = ~0u;                                                /* warns */

int main(void)
{
    char l1 = 1000;                                                     /* warns */
    char la[3] = { 1, 300, 'x' };                                       /* warns */
    struct S ls = { 500, 1 };                                           /* warns */
    char l3 = -200;                                                     /* warns */
    static unsigned char l4 = 0x1FF;                                    /* warns */
    printf("%d %d %d %d %d %d\n", f1(1), f8(1), f13(1), f16(0), f18(1), f19(0));
    printf("%d\n", g(1, 2));
    printf("%d %d %d %d %d %d %d\n", c1, c3, c4, s1, arr[1], st.c, s3);
    printf("%d %d %d %d %d\n", l1, la[1], ls.c, l3, l4);
    return 0;
}

/* The full-scale audit of 2026-12-16, C21 (w3\dg.c): the three warnings c90 lacks - a non-void function that falls
   off its end, an assignment used as a condition, a constant out of range for char in an initialiser. */
#include <stdio.h>
int f(int x) { if (x > 0) return 1; }
int main(void)
{
    int u = 0;
    char c = 1000;
    if (u = 3) printf("%d\n", u);
    return f(1) + c - c - 1;
}

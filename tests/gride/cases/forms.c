/* forms.c - the C90 forms c90 1.13 took (the c90 study, 2026-12-10): a name in its own initialiser, `int f();` as no
   parameter information, and an old-style (K&R) definition whose char, short and float parameters arrive promoted */
#include <stdio.h>
#include <stdlib.h>

int twice();                    /* no parameter information */

int twice(int x) { return 2 * x; }

int mix(c, s, f, n)             /* K&R */
char c;
short s;
float f;
int n;
{
    return c + s + (int)(f * 2) + n;
}

int main(void)
{
    int *p = (int *)malloc(4 * sizeof *p);      /* p in its own initialiser */
    p[0] = 21;
    printf("%d %d %d\n", twice(p[0]), mix('\001', 2, 1.5f, 1), (int)sizeof *p);
    free(p);
    return 0;
}

/* The full-scale audit of 2026-12-16, C17 (w3\in1.c): restrict, __restrict and __restrict__ as pointer qualifiers,
   taken and ignored (TI's cl6x takes restrict in its C89 mode). */
#include <stdio.h>
static void add(short *restrict d, const short *__restrict a, const short *__restrict__ b, int n)
{ int i; for (i = 0; i < n; i++) d[i] = (short)(a[i] + b[i]); }
int main(void) { short x[4] = { 1, 2, 3, 4 }, y[4] = { 10, 20, 30, 40 }, z[4]; add(z, x, y, 4);
  printf("%d %d %d %d\n", z[0], z[1], z[2], z[3]); return 0; }

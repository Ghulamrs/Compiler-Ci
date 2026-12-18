/* The full-scale audit of 2026-12-16, C14 (w3\c05.c:25): the right operand of || in #if is not evaluated, so its
   division by zero is no error (C90 6.4, 6.8.1). */
#include <stdio.h>
#if 2 || 1 / 0
#define A 1
#else
#define A 0
#endif
#if 0 && 1 / 0
#define B 1
#else
#define B 0
#endif
#if 1 ? 2 : 1 / 0
#define C 1
#else
#define C 0
#endif
int main(void) { printf("%d %d %d\n", A, B, C); return 0; }

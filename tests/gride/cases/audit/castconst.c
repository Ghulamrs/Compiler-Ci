/* The full-scale audit of 2026-12-16, C11: (int)3.9 is an integer constant expression (C90 6.4: a floating constant
   that is the immediate operand of a cast). */
#include <stdio.h>
int k4 = (int)3.9;
enum { E = (int)1.5 + 1 };
char arr[(int)2.9];
int main(void) { printf("%d %d %d\n", k4, (int)E, (int)sizeof arr); return 0; }

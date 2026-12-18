/* The full-scale audit of 2026-12-16, C7: an array's name on the left of '->' was refused. */
#include <stdio.h>
struct s { int a; struct s *n; } ss[2];
int main(void) { ss[0].n = &ss[1]; ss[1].a = 7; ss->a = 3; printf("%d %d\n", ss->n->a, ss[0].a); return 0; }

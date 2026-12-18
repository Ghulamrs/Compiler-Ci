/* The full-scale audit of 2026-12-16, C12 (w3\q2.c, q3.c): a member of a struct-valued assignment or comma expression -
   "codegen: this has no address", with no line. */
#include <stdio.h>
typedef struct { int x; int y[3]; } T;
T mk(int v) { T t; t.x = v; t.y[1] = v; t.y[2] = v * 2; return t; }
T g;
int main(void)
{
    T t;
    g = mk(7);
    printf("%d\n", (t = mk(3)).x);
    printf("%d\n", (g, t).x);
    printf("%d\n", (t = g).y[2]);
    printf("%d %d\n", mk(5).x, (1 ? g : t).x);
    return 0;
}

#include <stdio.h>
static x = 3;
const k = 4;
y;
*p;
f(a) { return a + x; }
g(a, b) char b; { return a * 10 + b; }
struct s { const m; volatile n; };
typedef t;
int main(void)
{
    static z = 5;
    register r = 6;
    const c = 7;
    struct s v = { 1, 2 };
    t w = 8;
    y = 9; p = &y;
    printf("%d %d %d %d %d %d %d %d %d %d %d\n", f(1), g(2, 3), k, z, r, c, v.m, v.n, w, *p, (int)sizeof(t));
    return 0;
}

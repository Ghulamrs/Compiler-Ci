/* The full-scale audit of 2026-12-16, C10: a struct tag declared again in an inner scope - "defined twice". */
#include <stdio.h>
struct s { int a; int b; };
int main(void)
{
    {
        struct s { char q; } loc;
        loc.q = 1;
        printf("%d %d\n", (int)sizeof(struct s), (int)loc.q);
    }
    printf("%d\n", (int)sizeof(struct s));
    return 0;
}

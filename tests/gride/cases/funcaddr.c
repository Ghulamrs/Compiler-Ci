/* funcaddr.c - c90 1.16 takes &f, f a function, as the same pointer as f, as C does and as TI's cl6x and Microsoft's
   cl take it (the user's Example.c, 2026-12-15): 1.15 took the address of the address and refused example(&myFcn)
   with "argument 1 of 'example' is 'void (*)(void)' and this is 'void (*)(void) *'" */
#include <stdio.h>

static int calls;
void myFcn(void) { calls++; }
int twice(int v) { return 2 * v; }
void example(void (*fcn)(void)) { fcn(); }

void (*g1)(void) = &myFcn;
void (*g2)(void) = myFcn;
int (*tab[2])(int) = { &twice, twice };

int main(void)
{
    void (*p)(void) = &myFcn;
    void (**pp)(void) = &p;
    int (*q)(int) = &twice;
    example(&myFcn);
    example(myFcn);
    example(&(myFcn));
    example(*myFcn);
    example(*&myFcn);
    (&myFcn)();
    (*pp)();
    g1();
    g2();
    printf("%d %d %d %d %d %d\n", calls, q(3), (&twice)(4), tab[0](5), tab[1](6),
           p == &myFcn && g1 == myFcn && &myFcn == myFcn);
    return 0;
}

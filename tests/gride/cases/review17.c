/* review17.c - c90 1.17, Fable 5.2's review of 2026-12-15; the expected output is Microsoft's cl's, for the same C,
   but for one line marked below, where C90 6.7.1 and cl differ.
   - an old-style definition's char, short and float parameters are converted to their declared types on entry
   - `()` gives no parameter information in a pointer, a typedef and a member, not only in a function's declaration
   - a parameter declared as a function is a pointer to one
   - `&*pf` is pf
   - a static object is in scope in its own initialiser, at file scope and in a block
   - an address made of an integer constant plus or minus an integer constant initialises a static pointer */
#include <stdio.h>
#include <stdlib.h>

int narrow(c, s, x) char c; short s; float x;
{
    printf("%d %d %d %d\n", (int)c, (int)s, (int)sizeof c, (int)sizeof s);
    return x == 1.5f;
}

int add(int a, int b) { return a + b; }
int inc();
int cmp();
typedef int handler();
struct tab { int (*fn)(); };

int apply(int f(int), int v) { return f(v); }
void call(void fn(void)) { fn(); }
static int hits;
void hit(void) { hits++; }
int dbl(int v) { return 2 * v; }

struct node { struct node *next; int v; };
struct node head = { &head, 1 };

static int *p1 = (int *)0x1000 + 4;
static char *p2 = (char *)0x1000 - 1;
static unsigned long u3 = (unsigned long)(char *)0x3000;

int main(void)
{
    int (*p)() = add;
    int (*g)(int) = inc;
    handler *h = add;
    struct tab t;
    void (*f)(void) = hit;
    int a[3];
    static struct node loc = { &loc, 2 };
    static int sz = sizeof sz;

    printf("%d\n", narrow(257, 65537, 1.5));                       /* cl: 1 1 1 2, then 1 */
    t.fn = add;
    printf("%d %d %d %d\n", p(3, 4), g(5), h(1, 2), t.fn(2, 2));
    a[0] = 3; a[1] = 1; a[2] = 2;
    qsort(a, 3, sizeof a[0], cmp);
    printf("%d %d %d\n", a[0], a[1], a[2]);
    printf("%d\n", apply(dbl, 4));
    call(hit);
    (&*f)();
    f = &*f;
    f();
    printf("%d %d\n", hits, (void *)&*f == (void *)hit);
    printf("%d %d %d %d\n", head.next == &head, loc.next->v, sz, head.v);
    printf("%lx %lx %lx\n", (unsigned long)p1, (unsigned long)p2, u3);
    return 0;
}

int inc(v) int v; { return v + 1; }
int cmp(a, b) void *a; void *b; { return *(int *)a - *(int *)b; }

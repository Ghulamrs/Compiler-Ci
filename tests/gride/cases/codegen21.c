/* codegen21.c - c90 1.21 (mending plan WP2.2): arr->m (C7), postfix ++/-- on a bit-field (C9), a member of a struct
   that an assignment, a comma or a ?: gives (C12), <stdbool.h> and <iso646.h> (C16), and a 1 MB stack (C19). */
#include <stdio.h>
#include <stdbool.h>
#include <iso646.h>

struct P { int x; int y; };
struct Q { struct P in[2]; int n; };
struct T { int x; int y[3]; };
struct B { unsigned u : 3; int s : 4; unsigned long w : 20; };

static struct P a[3];
static struct Q q;
static struct T g;

static struct T mk(int k) { struct T t; t.x = k; t.y[0] = k + 1; t.y[1] = k + 2; t.y[2] = k + 3; return t; }

static int c7(void) {
    struct P loc[2];
    a->x = 5; (a + 1)->y = 7; q.in->x = 9; loc->y = 4; (loc + 1)->x = 3;
    return a->x * 1000 + a[1].y * 100 + q.in[0].x * 10 + loc->y - (loc + 1)->x;
}

static void c9(void) {
    struct B b, *pb = &b;
    int p1, p2, p3, p4, k;
    b.u = 6; b.s = 7; b.w = 1048575;
    p1 = b.u++;
    p2 = b.u++;          /* wraps: 7 -> 0 */
    p3 = b.s++;          /* 7 -> -8 */
    p4 = pb->s--;
    for (k = 0; k < 10; k++) b.w++;
    printf("c9 %d %d %d %d %u %d %lu\n", p1, p2, p3, p4, (unsigned)b.u, (int)b.s, (unsigned long)b.w);
}

static void c12(void) {
    struct T t;
    int v1, v2, v3, v4;
    g = mk(10);
    v1 = (t = mk(3)).x;
    v2 = (g, t).x;
    v3 = (t = g).y[2];
    v4 = (v1 > 2 ? t : g).y[1];
    printf("c12 %d %d %d %d %d\n", v1, v2, v3, v4, mk(5).y[0] + (t = mk(7)).y[2]);
}

static int deep(int n) {
    int buf[5000], i, s = 0;
    for (i = 0; i < 5000; i++) buf[i] = i ^ n;
    for (i = 0; i < 5000; i += 37) s += buf[i];
    return n > 0 ? s + deep(n - 1) : s;
}

int main(void) {
    bool b = true;
    int k = 0;
    printf("c7 %d\n", c7());
    c9();
    c12();
    if (b and not k) k = 6 bitor 1;
    k xor_eq 2;
    printf("c16 %d %d %d %d\n", __bool_true_false_are_defined, k, (int)sizeof(bool), (int)(true + false));
    printf("c19 %d\n", deep(8));
    return 0;
}

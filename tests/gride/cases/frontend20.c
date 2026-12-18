/* c90 1.20 (the full-scale audit of 2026-12-16, mending plan WP2.1): the front end's refusals, each beside cl's answer.
   frontend20tab.c is a file of tables alone (C15 B), linked with this one. Built at -O0 and -O2 on both targets. */
#include <stdio.h>
#include <string.h>
/* C10: a tag declared again in a block is the block's own */
struct s { int a; int b; };
static int c10(void) {
    struct s outer;
    int r;
    outer.a = 1;
    {
        struct s { char q; } loc;
        loc.q = 1;
        r = (int)sizeof(struct s) + loc.q;         /* 1 + 1 */
        {
            struct s *p = &loc;                    /* the block's s */
            r += p->q;                             /* 3 */
        }
    }
    return r * 100 + (int)sizeof(struct s) + outer.a;   /* the outer s again: 300 + 8 + 1 */
}
static int c10b(void) {
    struct node { int v; struct node *next; } n1, n2;  /* self-reference in a block */
    struct t;                                           /* forward declaration in a block */
    struct t { int z; } tt;
    n1.v = 4; n1.next = &n2; n2.v = 5; n2.next = 0; tt.z = 6;
    return n1.next->v + tt.z;
}
/* a tag named in a block before it is defined there is one type (the review of WP2.1): cl and cl6x take all four */
static int c10c(void) {
    struct t *p;                                        /* named, then defined */
    struct t { int a; } v;
    struct a { struct b *pb; int x; } va;               /* two structs of a block that point at each other */
    struct b { struct a *pa; int y; } vb;
    struct n { struct n *nx; struct m *o; int v; } n1, n2;
    struct m { int k; } mm;
    typedef struct node NODE;                           /* a typedef of the tag before its body */
    struct node { NODE *next; int v; };
    NODE e1, e2;
    v.a = 7; p = &v;
    va.pb = &vb; vb.pa = &va; va.x = 3; vb.y = 4;
    n1.nx = &n2; n2.nx = 0; n2.v = 3; n1.o = &mm; mm.k = 4;
    e1.next = &e2; e2.next = 0; e2.v = 8;
    return e1.next->v * 100000 + p->a * 10000 + va.pb->y * 1000 + vb.pa->x * 100 + n1.nx->v * 10 + n1.o->k;
}
/* the file's tag used in a block before the block declares its own; a tag named only in a block is not the file's */
struct w { int a; };
static int c10d(void) {
    struct w *p; struct w x;
    struct only *none = 0;
    x.a = 3; p = &x;
    { struct w *q = p; struct w { char c; } y; y.c = 1; return q->a + y.c + (int)sizeof(struct w) + (none == 0); }
}
struct only { int k[3]; };
/* a run of labels is one statement (the review of WP2.1) */
static int labels(int a) {
    int r = 0;
    switch (a) {
    case 1: case 2: L1: case 3: r += 1;
    case 4: default: L2: L3: case 5: r += 10; break;
    case 6: { case 7: r += 100; } case 8: ;
    case 9: switch (r) { case 0: case 1: r += 1000; default: case 2: r += 5; } break;
    case 10: if (r == 0) case 11: r = 7; else case 12: r = 9; break;
    }
    if (a == 20) goto L1x;
    return r;
L1x: L2x: L3x: r = -1;
    return r;
}
/* C11: a floating constant cast to an integer */
int kfour = (int)3.9;
enum { E = (int)1.5 + 1, NEG = (int)-2.7 };
char arr[(int)2.9];
unsigned char big = (unsigned char)200.5;
static int c11(int x) {
    switch (x) { case (int)7.99: return 7; case (int)-1.5: return -1; }
    return 0;
}
/* C14 */
#if 2 || 1 / 0
#define C14A 1
#else
#define C14A 0
#endif
#if 0 && 1 % 0
#define C14B 0
#else
#define C14B 1
#endif
#if 1 ? 5 : 1 / 0
#define C14C 1
#endif
#if 0 ? 1 / 0 : 3
#define C14D 1
#endif
#if 0x100000000 & 0x100000000
#define C14E 1
#else
#define C14E 0
#endif
/* C17 */
#ifdef _MSC_VER
#define __restrict__ __restrict
#endif
static void copy(short *restrict d, const short *__restrict s, int n) { int i; for (i = 0; i < n; i++) d[i] = s[i]; }
static int add(int *__restrict__ a, int *restrict const b) { return *a + *b; }
int protof(short *restrict, short *restrict);
int protof(short *x, short *y) { return *x - *y; }
/* C22 */
static const char tri[] = "tri??/x41??=??(??)??!??<??>??-??'";
extern const int table[3];
extern int restrictName(void);
int main(void) {
    short a[3] = { 1, 2, 3 }, b[3];
    int i1 = 20, i2 = 22;
    copy(b, a, 3);
    printf("c10 %d %d %d %d %d\n", c10(), c10b(), c10c(), c10d(), (int)sizeof(struct only));
    { int i; printf("labels"); for (i = 0; i <= 12; i++) printf(" %d", labels(i)); printf(" %d\n", labels(20)); }
    printf("c11 %d %d %d %d %d %d %d\n", kfour, E, NEG, (int)sizeof arr, big, c11(7), c11(-1));
    printf("c14 %d %d %d %d %d\n", C14A, C14B, C14C, C14D, C14E);
    printf("c17 %d %d %d %d\n", b[2], add(&i1, &i2), protof(&b[2], &b[0]), 9);
    printf("c22 %s %d\n", tri, (int)strlen(tri));
    printf("c15 %d %d %d %d\n", table[0], table[1], table[2], restrictName());
    return 0;
}

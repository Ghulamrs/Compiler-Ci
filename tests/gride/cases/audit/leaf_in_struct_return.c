/* A small function called inside one that returns a struct: at -O2 its return is its own, not the caller's (c90 1.28:
   the body walked in place copied a struct from whatever rax held). And a qualifier after the type's name. */
#include <stdio.h>
typedef struct { double x, y, z; } Point;
typedef struct { int a; } Small;
typedef double (*Fun)(double);
typedef int Count;
static double twice(double v) { return v * 2; }
static int next(int v) { return v + 1; }
static int pick(int k) { switch (k) { case 1: return 10; case 2: return 20; default: return next(k); } }
static Point move(Point const p, double by) { Point q; q.x = p.x + twice(by); q.y = twice(p.y) - by; q.z = next(4); return q; }
static Small small(int k) { Small s; s.a = next(k) * next(k + 1) + pick(2) + pick(9); return s; }
int main(void) {
    Point p = { 1, 2, 3 }, r; Fun volatile f = twice; Count const n = 3; Count i;
    for (i = 0; i < n; i++) { r = move(p, i); printf("%.1f %.1f %.1f %d\n", r.x, r.y, r.z, small(i).a); p = r; }
    printf("%.1f\n", f(r.x));
    return 0;
}

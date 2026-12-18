// expect: 0
/* The variadic part starts after every named parameter, however many there are. On the
   Microsoft ABI the first four travel in registers and are homed by the callee, the rest are
   on the stack above them, and va_start has to step past both: with a fifth named parameter
   c90 pointed it at that parameter instead (vd_named_before_dots, found 2026-12-18). Three to
   seven named parameters, one of them a double, with integer and double variadic arguments. */
#include <stdarg.h>
#include <stdio.h>

static int three(int a, int b, int n, ...)
{
    va_list ap; int s = a + b, i;
    va_start(ap, n);
    for (i = 0; i < n; i++) s += va_arg(ap, int) * (i + 1);
    va_end(ap);
    return s;
}
static int four(int a, int b, int c, int n, ...)
{
    va_list ap; int s = a + b + c, i;
    va_start(ap, n);
    for (i = 0; i < n; i++) s += va_arg(ap, int) * (i + 1);
    va_end(ap);
    return s;
}
static int five(int a, int b, int c, int d, int n, ...)
{
    va_list ap; int s = a + b + c + d, i;
    va_start(ap, n);
    for (i = 0; i < n; i++) s += va_arg(ap, int) * (i + 1);
    va_end(ap);
    return s;
}
static int seven(int a, double x, int c, int d, int e, int f, int n, ...)
{
    va_list ap; int s = a + c + d + e + f + (int)(x * 2), i;
    double t;
    va_start(ap, n);
    for (i = 0; i < n; i++) s += va_arg(ap, int) * (i + 1);
    t = va_arg(ap, double);
    va_end(ap);
    return s + (int)(t * 4);
}
static void say(int a, int b, int c, int d, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    (void)a; (void)b; (void)c; (void)d;
}

int main(void)
{
    int r3 = three(1, 2, 3, 10, 20, 30);
    int r4 = four(1, 2, 3, 3, 10, 20, 30);
    int r5 = five(1, 2, 3, 4, 3, 10, 20, 30);
    int r7 = seven(1, 1.5, 3, 4, 5, 6, 2, 10, 20, 2.25);
    printf("%d %d %d %d\n", r3, r4, r5, r7);
    say(1, 2, 3, 4, "%d %d %d\n", 10, 20, 30);
    return (r3 == 143 && r4 == 146 && r5 == 150 && r7 == 81) ? 0 : 1;
}

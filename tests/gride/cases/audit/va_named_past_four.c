/* va_start after four, five and six named parameters: on Windows the variadic part starts past the last of them,
   not at the fifth (c90 1.28) */
#include <stdarg.h>
#include <stdio.h>
static int four(int a, int b, int c, int d, ...) { va_list p; int x, y; va_start(p, d); x = va_arg(p, int); y = va_arg(p, int); va_end(p); return a + b + c + d + x * 10 + y * 100; }
static int five(int a, int b, int c, int d, int e, ...) { va_list p; int x, y; va_start(p, e); x = va_arg(p, int); y = va_arg(p, int); va_end(p); return a + b + c + d + e + x * 10 + y * 100; }
static double six(int a, double b, int c, double d, int e, double f, ...) { va_list p; double x; int y; va_start(p, f); x = va_arg(p, double); y = va_arg(p, int); va_end(p); return a + b + c + d + e + f + x * 10 + y * 100; }
int main(void) {
    printf("%d\n", four(1, 1, 1, 1, 2, 3));
    printf("%d\n", five(1, 1, 1, 1, 1, 2, 3));
    printf("%.1f\n", six(1, 1.0, 1, 1.0, 1, 1.0, 2.5, 3));
    return 0;
}

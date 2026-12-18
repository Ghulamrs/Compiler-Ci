/* c90 1.26: a ; on its own at file scope is passed over, as TI's cl6x, cl and gcc pass it over - here what an empty
   macro leaves of the user's INIT_STRA(TESTER, test, { 0.0 }); (2026-12-18); it was "expected a type". */
#include <stdio.h>

typedef struct { double x; double y; unsigned char w; double z; } TESTER;

#define INIT_STRA(T,V,I)

TESTER test;

INIT_STRA(TESTER, test, { 0.0 });
;

int main(void) {
    test.w = 7;
    printf("%g %d %g\n", test.x, test.w, test.z);
    return 0;
};

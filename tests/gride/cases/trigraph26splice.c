/* c90 1.26: a ??/ at the end of a // comment's line still draws the warning - it carries the next line into the
   comment, so n = 2 is not compiled, as C90 and TI's cl6x have it (Microsoft's cl, without /Zc:trigraphs, prints 2). */
#include <stdio.h>

int n = 1;

int main(void) {
    // the next line is joined to this comment ??/
    n = 2;
    printf("%d\n", n);
    return 0;
}

/* The full-scale audit of 2026-12-16, C16: <stdbool.h> (an extension to C90, as TI ships it) and <iso646.h> (C90
   Amendment 1) - "cannot find <stdbool.h>". */
#include <stdbool.h>
#include <iso646.h>
#include <stdio.h>
int main(void)
{
    bool b = true;
    if (b and not 0) printf("and not\n");
    printf("%d %d %d\n", (int)b, (int)false, __bool_true_false_are_defined);
    return 0;
}

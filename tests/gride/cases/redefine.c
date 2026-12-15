/* redefine.c - c90 1.14: a macro defined again differently is said, and the later definition taken (C90 6.8.3 asks a
   diagnostic): the program's own twice, the program's after the library's, and the library's after the program's */
#define EOF (-2)
#include <stdio.h>
#define LIMIT 1
#define LIMIT 2
#define NULL 0L

int main(void)
{
    int *p = NULL;
    printf("%d %d %d\n", LIMIT, EOF, p == 0);
    return 0;
}

/* codegen21stack.c - c90 1.21 (C19, after the review of WP2.2): the stack of c90's own C6747 link lies below the
   program whatever the sizes of its sections. lnk6x lays the sections of one memory range out by size, the largest
   first, so 2.4 MB of .bss and 1.2 MB of data went below a stack that was only named first; it has a range of its
   own now. Addresses are compared, not printed: they move with the runtime. */
#include <stdio.h>
#include <stdlib.h>

static int huge[600000];            /* 2.4 MB, not initialised */
static int hdata[300000] = { 1 };   /* 1.2 MB, initialised */

int main(void) {
    int loc;
    char *heap = (char *)malloc(16);
    unsigned long s = (unsigned long)&loc;
    int below = s < (unsigned long)huge && s < (unsigned long)hdata && s < (unsigned long)main &&
                heap != 0 && s < (unsigned long)heap;
    huge[599999] = 2;
    printf("%s %d\n", below ? "the stack is below the program" : "THE STACK IS ABOVE PART OF THE PROGRAM",
           huge[599999] + hdata[0]);
    return 0;
}

/* MAIN.C - linked with HELP.OBJ, which c90 1.14 hands to the link where 1.13 compiled it as C */
#include <stdio.h>
int help_value(void);
int main(void) { printf("help %d\n", help_value()); return 0; }

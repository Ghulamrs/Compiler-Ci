/* inlineA.c, with inlineB.c - c90 1.17: a non-static inline definition is each file's own, as C99 6.7.4/7 has it, and
   two files that include it link (1.15 and 1.16: "twice already defined"); and a static function of one name in each
   file stays each file's own on Windows (MASM made every PROC public). The expected output is Microsoft's cl's. */
#include <stdio.h>
#include "inl.h"
static int h(void) { return 1; }
int other(void);
int main(void) { printf("%d %d %d\n", twice(2), other(), h()); return 0; }

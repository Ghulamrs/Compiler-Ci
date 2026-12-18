/* asmwordsopt.c - c90 1.22 (the review of WP2.4): `option` in two spellings. Both are given up on one last
   OPTION NOKEYWORD line; a second such line after the first could not be read. For GRIDE's masm, which keeps the
   two names apart (ml64 takes no two names that differ only in case). */
#include <stdio.h>
int Option = 1, option = 2;
int main(void) { printf("%d\n", Option * 10 + option); return 0; }

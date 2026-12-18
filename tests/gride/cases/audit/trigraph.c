/* The full-scale audit of 2026-12-16, C22: the nine trigraphs replaced in phase 1 (C90 5.1.1.2), with a warning. */
#include <stdio.h>
int main(void) { printf("%s\n", "tri??/x41"); printf("%s\n", "??=??(??)??!??<??>??-??'"); return 0; }

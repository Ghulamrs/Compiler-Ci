/* inlineB.c - see inlineA.c */
#include "inl.h"
static int h(void) { return 20; }
int other(void) { return twice(5) + h(); }

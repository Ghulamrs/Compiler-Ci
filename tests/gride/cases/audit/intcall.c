#include <stdio.h>
int ticks; interrupt void tick(void) { ticks++; }
int main(void) { tick(); tick(); printf("ticks %d\n", ticks); return 0; }

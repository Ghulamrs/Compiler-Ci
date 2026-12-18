/* asmwordsreg2b.c - see asmwordsreg2a.c: the names it defines, declared and used here, and a static of its own */
#include <stdio.h>
extern int k1(int x);
extern int ymm2, zmm31, xmm16, K7, dr7, mm1, tmm0, bnd1, tr3;
extern int cr0(int x);
static int ymm0(int x) { return x - 1; }

int main(void) {
    printf("%d %d %d\n", k1(6) + ymm2 + cr0(0), zmm31 + xmm16 + K7 + dr7 + mm1 + tmm0 + bnd1 + tr3, ymm0(cr0(4)));
    return 0;
}

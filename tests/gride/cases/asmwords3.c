/* asmwords3.c - c90 1.22 (the review of WP2.4): words the first list of reserved words missed (jnz, setz, fwait:
   ml64 refuses them as names), `_bss` beside zeroed data (the segment's own name to ml64) and `section` (a word of
   GRIDE's masm), as functions and as objects */
#include <stdio.h>

int jnz(int x) { return x + 1; }
int setz = 3;
static int fwait(int x) { return x * 2; }
int loopnz = 4, setna = 5;
int _bss = 6;
int zeroed[100];
static int quiet;
int section = 7;
int cmovz(int a, int b) { return a > b ? a : b; }

int main(void) {
    zeroed[99] = setz;
    quiet = fwait(loopnz);
    _bss += zeroed[99];
    section += setna;
    printf("%d %d %d %d %d %d\n", jnz(41), setz, quiet, _bss, section, cmovz(setna, loopnz));
    return 0;
}

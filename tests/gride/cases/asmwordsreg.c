/* asmwordsreg.c - c90 1.22 (the mending plan's question Q3, as the user decided it): xmm0-xmm15, the registers
   Windows code carries floating-point values in, are refused on Windows as C names, by name; the C6747's assembler
   takes them. Every other register's name builds (asmwordsreg2a.c, asmwordsreg2b.c) */
#include <stdio.h>
int xmm0 = 1;
int main(void) { printf("%d\n", xmm0); return 0; }

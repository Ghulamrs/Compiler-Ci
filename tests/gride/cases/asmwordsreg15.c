/* asmwordsreg15.c - c90 1.22 (question Q3, after Fable 5.2's review of its commit): xmm15, the last of the sixteen
   names refused on Windows - asmwordsreg.c has the first; the C6747's assembler takes it. xmm16 builds
   (asmwordsreg2a.c) */
#include <stdio.h>
int xmm15(int x) { return x + 1; }
int main(void) { printf("%d\n", xmm15(41)); return 0; }

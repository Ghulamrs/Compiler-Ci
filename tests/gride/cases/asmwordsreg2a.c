/* asmwordsreg2a.c - c90 1.22 (the mending plan's question Q3, as the user decided it): with asmwordsreg2b.c,
   names of x64 registers other than xmm0-xmm15 - mask, vector, control, debug, MMX, tile and bound registers -
   defined in this file and used in that one: names like any other word, given up with OPTION NOKEYWORD.
   tr3, the 486's test register, is no word of ml64's and is not given up: an ordinary name */
int k1(int x) { return x + 1; }
int ymm2 = 35;
int cr0(int x) { return x * 2; }
int zmm31 = 3, xmm16 = 4, K7 = 5, dr7 = 6, mm1 = 7, tmm0 = 8, bnd1 = 9, tr3 = 10;

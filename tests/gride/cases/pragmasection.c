/* TI's placement pragmas: DATA_SECTION is ignored and said, the object staying in its own section; CODE_SECTION is honoured
   on the C6747 (1.29) - f in .text:f - and ignored and said on Windows. */
#pragma DATA_SECTION(t, ".tdata")
int t[4];
#pragma CODE_SECTION(f, ".text:f")
int f(void) { return t[0]; }

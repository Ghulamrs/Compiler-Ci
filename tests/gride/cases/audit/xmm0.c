/* The full-scale audit of 2026-12-16, C4 and question Q3: a C name that is an x64 register (xmm0, ml64's k1-k7) is
   refused on Windows with a plain message, as the user decided. */
int xmm0 = 1;
int main(void) { return xmm0 - 1; }

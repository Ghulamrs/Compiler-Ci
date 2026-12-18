/* c90 1.20, C15 C: two members of one name are an error, as cl6x 8.2.2, 8.3.13 and 8.5.0 say ("has already been
   declared"); 1.19 took the struct without a word, and s.r reached the first r. */
struct S { int a; char r[4]; int b; char r[8]; };
int main(void) { struct S s; s.r[0] = 1; return sizeof s.r; }

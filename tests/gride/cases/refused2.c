/* refused2.c - see refused.c: & of a function's address is no lvalue's (6.3.3.2) */
int f(void) { return 1; }
int main(void) { int (**pp)(void) = & &f; return pp != 0; }

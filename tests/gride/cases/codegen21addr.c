/* codegen21addr.c - c90 1.21 (C12): an assignment is no lvalue in C, and has no address */
int a, b;
int main(void) { int *p = &(a = b); return *p; }

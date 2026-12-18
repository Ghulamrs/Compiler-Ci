/* codegen21mem.c - c90 1.21 (C12): a member of a struct value has no address */
struct T { int x; } g, h;
struct T mk(void) { return g; }
int main(void) { int *p = &(g = h).x; return *p; }

struct S { int a; char r[4]; int b; char r[8]; };
int main(void) { struct S s; s.r[0] = 1; return sizeof s.r; }

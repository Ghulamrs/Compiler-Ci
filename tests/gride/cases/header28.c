/* c90 1.28: a C library function called with no declaration has its header named in the warning; ours, which no
   header of the library declares, does not. run-c90.ps1, header28. */
int a[2] = { 1, -2 }, b[2];
int main(void) { memcpy(b, a, sizeof b); return abs(b[1]) + ours(b); }
int ours(int *p) { return p[0]; }

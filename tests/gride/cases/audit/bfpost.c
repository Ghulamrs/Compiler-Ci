/* The full-scale audit of 2026-12-16, C9: postfix ++ and -- on a bit-field were refused; the old value, and the field
   wrapping at its width. */
#include <stdio.h>
struct b { unsigned a : 3; int s : 4; } v;
int main(void)
{
    unsigned o; int t;
    v.a = 6; o = v.a++; printf("%u %u\n", o, (unsigned)v.a);
    o = v.a++; printf("%u %u\n", o, (unsigned)v.a);
    o = v.a--; printf("%u %u\n", o, (unsigned)v.a);
    v.s = -8; t = v.s--; printf("%d %d\n", t, (int)v.s);
    v.s = 7; t = v.s++; printf("%d %d\n", t, (int)v.s);
    return 0;
}

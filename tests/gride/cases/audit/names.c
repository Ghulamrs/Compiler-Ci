/* The full-scale audit of 2026-12-16, C4 (w3\kw\f_<name>.c, v_<name>.c): C names that are words of the x64 assembler
   stop the build on Windows - ml64 with c90's own driver, GRIDE's masm in an IDE build. cl builds them all. */
#include <stdio.h>
int alias(int x) { return x + 1; }
int code(int x) { return x + 2; }
int frame(int x) { return x + 3; }
int option(int x) { return x + 4; }
int repeat(int x) { return x + 5; }
int echo(int x) { return x + 6; }
int str = 10, addr = 20, equ = 30, extrn = 40, imagerel = 50, real4 = 60, real8 = 70, sectionrel = 80, subtitle = 90;
int main(void)
{
    printf("%d %d %d %d %d %d\n", alias(1), code(1), frame(1), option(1), repeat(1), echo(1));
    printf("%d\n", str + addr + equ + extrn + imagerel + real4 + real8 + sectionrel + subtitle);
    return 0;
}

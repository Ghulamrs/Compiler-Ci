/* asmwords2b.c - see asmwords2a.c: the names it defines, declared and used here */
#include <stdio.h>
extern int frame(int x);
extern int setp, jnz;
extern int lock(int x);
extern int echo(int x);

int main(void) {
    setp += 1;
    printf("%d %d %d %d %d\n", frame(41), setp, lock(21), jnz, echo(3));
    return 0;
}

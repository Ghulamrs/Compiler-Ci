/* codegen21isr.c - c90 1.21 (C23, after the review of WP2.2): a call of an interrupt function in every spelling,
   chosen by -DFORM=n. For the C6747 each is refused; for Windows the word makes an ordinary function, as the pragma
   does, and the program prints "ticks 2" (the audit's p13.c is form 1).
     1  interrupt, then tick()          2  __interrupt, then tick()        3  (tick)()
     4  (*tick)()                       5  (&tick)(), made before #pragma INTERRUPT names tick */
#include <stdio.h>
int ticks;
#if FORM == 5
void tick(void);
#elif FORM == 2
__interrupt void tick(void) { ticks++; }
#else
interrupt void tick(void) { ticks++; }
#endif
int main(void) {
#if FORM == 3
    (tick)(); (tick)();
#elif FORM == 4
    (*tick)(); (*tick)();
#elif FORM == 5
    (&tick)(); (&tick)();
#else
    tick(); tick();
#endif
    printf("ticks %d\n", ticks);
    return 0;
}
#if FORM == 5
#pragma INTERRUPT(tick)
void tick(void) { ticks++; }
#endif

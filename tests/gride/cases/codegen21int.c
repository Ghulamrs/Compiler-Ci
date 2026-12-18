/* codegen21int.c - c90 1.21 (C23): a call of an interrupt function, made before #pragma INTERRUPT names it */
int ticks; void tick(void);
int main(void) { tick(); return ticks; }
#pragma INTERRUPT(tick)
void tick(void) { ticks++; }

#include <stdio.h>
int B3(int x) { return x + 1; }
int a4 = 5; int b15 = 7; static int A0 = 3;
int a10(int x) { return x * 2 + a4 + b15 + A0; }
int main(void) { printf("%d %d\n", B3(41), a10(1)); return 0; }

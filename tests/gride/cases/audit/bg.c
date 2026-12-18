#include <stdio.h>
int big(int n) { int a[20000]; int i, s = 0; for (i = 0; i < 20000; i++) a[i] = i ^ n; for (i = 0; i < 20000; i += 37) s += a[i]; return s; }
int mid(int n) { int a[5000]; int i, s = 0; for (i = 0; i < 5000; i++) a[i] = i ^ n; for (i = 0; i < 5000; i += 37) s += a[i]; return s; }
int mid2(int n) { int a[9000]; int i, s = 0; for (i = 0; i < 9000; i++) a[i] = i ^ n; for (i = 0; i < 9000; i += 37) s += a[i]; return s; }
int main(void) { printf("%d\n", mid(3)); printf("%d\n", mid2(3)); printf("%d\n", big(3)); return 0; }

/* asmwords2a.c - c90 1.22 (the review of WP2.4): with asmwords2b.c, names that are words of the assembler, defined
   in this file and used in that one. `frame` was a word of every file with a function (PROC FRAME) and could be
   defined only as `$frame`; `setp` and `lock` are instructions neither file writes; `jnz` was missing from the list
   of reserved words. */
int frame(int x) { return x + 1; }
int setp = 5;
int lock(int x) { return x * 2; }
int jnz = 7;
static int push(int x) { return x - 3; }
int echo(int x) { return push(x) + 100; }

/* c90 1.20, C15 B: a file of tables alone compiles - 1.19 said "the file defines no functions". With frontend20.c. */
const int table[3] = { 1, 2, 3 };
#ifdef _MSC_VER
int restrictName(void) { return 9; }
#else
/* `restrict` is still a name of C90's where it qualifies no pointer (cl and cl6x take it as their keyword) */
static int restrict = 9;
int restrictName(void) { return restrict; }
#endif

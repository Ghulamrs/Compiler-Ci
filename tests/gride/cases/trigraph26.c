/* c90 1.26: trigraphs in comments are replaced, as C90 5.1.1.2 asks, but draw no warning (the user's report of
   2026-12-18). This file has them in comments only, so it builds with no trigraph warning: (??) ??< ??= ??! */
#include <stdio.h>

int a = 1, b = 1, n = 5;

int main(void) {
    if((a==1) && (b==1)) { // count down timer if required(??)
        n--;
    }
    /* a ??/ in a block comment, at a line's end, splices only the comment ??/
       and the comment goes on */
    printf("%d\n", n); // ??- ??' ??>
    return 0;
}

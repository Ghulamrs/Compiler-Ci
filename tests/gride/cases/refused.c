/* refused.c - c90 1.17 says these, as cl does: inline on an object (C2433), & of a function's address, and a macro
   defined again against the command line's -DLEVEL=1 (C4005, a warning). */
#define LEVEL 2
inline int gv = 3;

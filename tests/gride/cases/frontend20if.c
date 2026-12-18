/* c90 1.20, C14: a division by zero in an operand that is evaluated is still an error */
#if 0 || 1 / 0
#endif
int main(void) { return 0; }

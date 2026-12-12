/* Not part of Sozobon: forced into every Sozobon source file built for the board with GCC
 * (-include). Sozobon is K&R C and leaves library functions undeclared, or declares them inside
 * one function and calls them from another; GCC 14 rejects the resulting clash of implicit
 * declarations. Declaring them once, in Sozobon's own K&R style, settles it without editing the
 * sources. */
char *strcpy(), *strcat(), *strncpy(), *strchr(), *strrchr();
char *malloc(), *calloc(), *realloc(), *getenv();

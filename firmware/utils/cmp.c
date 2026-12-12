/* cmp <file1> <file2> -- compare two files byte by byte, as Linux's cmp does: silent and exit status
 * 0 if they are the same; otherwise "<file1> <file2> differ: byte N, line L" (counted from 1), or
 * "cmp: EOF on <file> after byte N" if one is a prefix of the other, and status 1. Status 2 if a
 * file cannot be opened. Built on firmware/libc, so it is a relocatable program like the rest. */
#include "stdio.h"

int main(int argc, char **argv)
{
    FILE *a, *b;
    long byte = 1, line = 1;
    int ca, cb;

    if (argc != 3) {
        fprintf(stderr, "usage: cmp <file1> <file2>\n");
        return 2;
    }
    if (!(a = fopen(argv[1], "rb"))) {
        fprintf(stderr, "cmp: %s: No such file or directory\n", argv[1]);
        return 2;
    }
    if (!(b = fopen(argv[2], "rb"))) {
        fprintf(stderr, "cmp: %s: No such file or directory\n", argv[2]);
        return 2;
    }
    for (;; byte++) {
        ca = getc(a);
        cb = getc(b);
        if (ca != cb) {
            if (ca == EOF || cb == EOF)
                printf("cmp: EOF on %s after byte %ld\n", ca == EOF ? argv[1] : argv[2], byte - 1);
            else
                printf("%s %s differ: byte %ld, line %ld\n", argv[1], argv[2], byte, line);
            return 1;
        }
        if (ca == EOF)
            return 0;
        if (ca == '\n')
            line++;
    }
}

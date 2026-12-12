/* Tests for the ported-program C library, run on the board as a DOS program:
 *     libctest one "two words"
 * The relocation and basepage the DOS set up, sprintf against glibc's own output, the heap under
 * churn, and stdio round trips through a file. */
#include "stdio.h"
#include "stdlib.h"
#include "string.h"
#include "dosabi.h"

extern struct dos_basepage *__basepage;   /* crt0.S */
extern void _start(void);
extern int libc_report_memory;
static const char *in_text = "a string in .rodata, so in the text";

static int pass, fail;
static void check(int ok, const char *what)
{
    if (ok) pass++;
    else { fail++; printf("   FAIL %s\n", what); }
}

static const struct { const char *f; long i; const char *s; const char *want; } fcs[] = {
#include "fmtcases.inc"
};

#define NB 120
static unsigned char *blk[NB];
static unsigned sz[NB];

static int intact(int i)
{
    unsigned j;
    for (j = 0; j < sz[i]; j++)
        if (blk[i][j] != (unsigned char)(i * 7 + j))
            return 0;
    return 1;
}
static void fill(int i, unsigned n)
{
    unsigned j;
    sz[i] = n;
    blk[i] = malloc(n);
    if (blk[i])
        for (j = 0; j < n; j++) blk[i][j] = (unsigned char)(i * 7 + j);
}

int main(int argc, char **argv)
{
    char buf[100], want[100];
    unsigned i, bad;
    int c, ok, n;
    FILE *f;
    char *p;

    struct dos_basepage *bp = __basepage;

    libc_report_memory = 1;
    printf("\n-- suite libc\n");
    check(argc == 3 && !strcmp(argv[1], "one") && !strcmp(argv[2], "two words"),
          "argv: split at spaces, double quotes group words");
    check(bp->p_tbase == (unsigned long)_start && bp->p_tbase == bp->p_lowtpa + 256,
          "relocated: _start is the text, just past the basepage");
    check((unsigned long)in_text >= bp->p_tbase && (unsigned long)in_text < bp->p_dbase &&
          !strcmp(in_text, "a string in .rodata, so in the text"),
          "relocated: a pointer in the data points into the text");
    check((unsigned long)&pass >= bp->p_bbase && (unsigned long)&pass < bp->p_bbase + bp->p_blen,
          "relocated: a bss variable is in the bss");
    check((unsigned long)buf < bp->p_hitpa && (unsigned long)buf > bp->p_hitpa - 32768,
          "the stack is the top 32KB of the program's memory");
    check((unsigned char)bp->p_cmdlin[0] == strlen(bp->p_cmdlin + 1) &&
          !strcmp(bp->p_cmdlin + 1, "one \"two words\""),
          "the basepage's command line: a length, then the arguments");

    for (i = bad = 0; i < sizeof fcs / sizeof fcs[0]; i++) {
        if (fcs[i].s) sprintf(buf, fcs[i].f, fcs[i].s);
        else          sprintf(buf, fcs[i].f, fcs[i].i);
        if (strcmp(buf, fcs[i].want)) {
            bad++;
            printf("   sprintf(\"%s\") gave \"%s\", glibc gives \"%s\"\n", fcs[i].f, buf, fcs[i].want);
        }
    }
    printf("   %u formats compared with glibc, %u differ\n", (unsigned)(sizeof fcs / sizeof fcs[0]), bad);
    check(bad == 0, "sprintf matches glibc");

    for (i = 0; i < NB; i++) fill(i, (i * 37) % 700 + 1);
    for (i = ok = 0; i < NB; i++) ok += blk[i] != 0;
    check(ok == NB, "120 blocks of 1..700 bytes allocated");
    for (i = 0; i < NB; i += 3) { free(blk[i]); blk[i] = 0; }
    for (i = 0; i < NB; i += 3) fill(i, (i * 53) % 900 + 1);
    for (i = ok = 0; i < NB; i++) ok += blk[i] && intact(i);
    check(ok == NB, "after freeing a third and reallocating, every block holds its own bytes");
    p = realloc(blk[5], 3000);
    check(p != 0, "realloc grows a block");
    for (i = 0, ok = 1; p && i < sz[5]; i++) ok &= (unsigned char)p[i] == (unsigned char)(5 * 7 + i);
    check(ok, "... keeping its contents");
    blk[5] = (unsigned char *)p; sz[5] = 0;
    check(malloc(400000) == 0, "an allocation larger than the heap returns NULL");
    p = calloc(100, 3);
    for (i = 0, ok = p != 0; ok && i < 300; i++) ok &= p[i] == 0;
    check(ok, "calloc returns zeroed memory");

    f = fopen("libc.tmp", "w");
    check(f != 0, "fopen w creates a file");
    for (i = n = 0; f && i < 300; i++) n += fprintf(f, "line %u of the test file\n", i);
    fputc('!', f);
    check(f && fclose(f) == 0, "fprintf 300 lines and fclose");
    f = fopen("./libc.tmp", "r");
    check(f != 0, "fopen r, with a ./ in the name");
    for (i = 0, ok = f != 0; ok && i < 300; i++) {
        sprintf(want, "line %u of the test file\n", i);
        ok = fgets(buf, sizeof buf, f) && !strcmp(buf, want);
    }
    check(ok, "fgets reads the 300 lines back across 512-byte buffers");
    c = getc(f);
    check(c == '!' && ungetc(c, f) == '!' && getc(f) == '!', "getc and ungetc");
    check(getc(f) == EOF && feof(f), "then EOF");
    fclose(f);
    f = fopen("libc.tmp", "a");
    fputs("\nappended\n", f);
    fclose(f);
    f = fopen("libc.tmp", "r");
    for (ok = 0; f && fgets(buf, sizeof buf, f); )
        ok = !strcmp(buf, "appended\n");
    check(ok, "fopen a appends");
    fclose(f);
    check(rename("libc.tmp", "libc2.tmp") == 0 && fopen("libc.tmp", "r") == 0, "rename");
    check(remove("libc2.tmp") == 0 && fopen("libc2.tmp", "r") == 0, "remove");
    check(fopen("nosuch/x.txt", "r") == 0, "fopen of a missing file returns NULL");

    printf("RESULT libc pass=%d fail=%d\n", pass, fail);
    return fail != 0;
}

/* The DOS system call dispatcher. See dosabi.h for the interface.
 *
 * `regs` is the register frame syscall.S saved, in the order movem leaves it:
 *   regs[0..7]  = d0..d7      regs[8..14] = a0..a6
 * Writing regs[R_D0] is how a result reaches the caller, because the stub restores from this
 * frame on its way out.
 */
#include "board.h"
#include "dosabi.h"
#include "lib/fatfs/ff.h"

extern void trap1_entry(void);   /* syscall.S */
extern void con_puts(const char *s);
extern void con_puthex8(unsigned char v);
extern void con_puthex32(unsigned long v);

#define R_D0 0
#define R_D1 1
#define R_D2 2
#define R_A0 8

#define NFILES 4

static FIL   files[NFILES];
static char  in_use[NFILES];

/* Reads are staged through a buffer the DOS owns rather than handing FatFs a pointer into the
 * calling program. Two reasons, one of them a bug.
 *
 * The design reason: the filesystem layer should never see a user pointer. Validating it and
 * copying is what lets a future version reject a bad one instead of letting FatFs write through
 * it.
 *
 * The bug this was written for: handing FatFs a destination in the program's space appeared to
 * produce a short count -- f_read copied all ten bytes of a ten-byte file and reported five.
 *
 * THAT DIAGNOSIS IS NOW KNOWN TO BE WRONG, and the correction is kept here so nobody trusts it.
 * DOS_READ_RAW below hands FatFs the caller's own pointer, in this same binary, and measured
 * 10/10 and 8/8 correct against the same file -- so a destination in the program's address
 * space is not the trigger. The staging is retained for the design reason above, which stands on
 * its own, but it should not be read as a fix for anything.
 *
 * What the underlying fault actually is remains open. Reverting to the pre-staging source
 * produced three different failures in a row -- an illegal instruction partway through a valid
 * instruction, an address error fetching an odd address popped by an rts, and the CPU executing
 * the boot ROM's SRAM test pattern in high memory -- every one a corrupted PC rather than
 * corrupted code, with SRAM proved byte-identical to the ELF before and after. It then ran 15/15
 * clean and has not reproduced since. See docs/board-notes.md. */
static char  rdstage[512];
static const char *prog_args = "";

void dos_set_args(const char *s)
{
    prog_args = s;
}

/* Install the handler. The write goes to $100084 rather than $000084 because the low 1KB is
 * write-protected in region 0 -- those are the same cells, and the alias is exempt, so this
 * needs no unprotecting and leaves the trap armed for everything else. */
void dos_install_trap(void)
{
    *(volatile unsigned long *)(0x100000UL + 33 * 4) = (unsigned long)&trap1_entry;
}

static long sys_gets(char *buf, long max)
{
    long n = 0;
    for (;;) {
        char c = (char)con_getc();
        if (c == '\r' || c == '\n') { con_puts("\n"); break; }
        if (c == 8 || c == 127) {
            if (n) { n--; con_puts("\b \b"); }
            continue;
        }
        if (c < 32 || n >= max - 1)
            continue;
        buf[n++] = c;
        con_putc(c);
    }
    buf[n] = 0;
    return n;
}

static long sys_open(const char *path)
{
    int i;
    for (i = 0; i < NFILES; i++)
        if (!in_use[i]) {
            if (f_open(&files[i], path, FA_READ) != FR_OK)
                return DOS_EIO;
            in_use[i] = 1;
            return i;
        }
    return DOS_EIO;
}

static int valid(long h)
{
    return h >= 0 && h < NFILES && in_use[h];
}

void dos_syscall(unsigned long *regs)
{
    long fn = (long)(short)(regs[R_D0] & 0xFFFF);   /* function number is a word */
    long r  = DOS_EBADCALL;

    switch (fn) {
    case DOS_PUTC:
        con_putc((char)regs[R_D1]);
        r = 0;
        break;
    case DOS_PUTS:
        con_puts((const char *)regs[R_A0]);
        r = 0;
        break;
    case DOS_GETC:
        r = con_getc();
        break;
    case DOS_GETS:
        r = sys_gets((char *)regs[R_A0], (long)regs[R_D1]);
        break;
    case DOS_OPEN:
        r = sys_open((const char *)regs[R_A0]);
        break;
    case DOS_READ: {
        long h    = (long)regs[R_D1];
        char *dst = (char *)regs[R_A0];
        long want = (long)regs[R_D2];
        long got  = 0;

        if (!valid(h)) { r = DOS_EBADHANDLE; break; }
        if (want < 0) { r = DOS_EBADCALL; break; }
        r = 0;
        /* Chunked, because the staging buffer is one sector and the caller may ask for more. */
        while (want > 0) {
            UINT n = 0;
            UINT chunk = (UINT)(want > (long)sizeof rdstage ? (long)sizeof rdstage : want);
            if (f_read(&files[h], rdstage, chunk, &n) != FR_OK) {
                r = DOS_EIO;
                break;
            }
            if (n == 0)
                break;              /* end of file */
            { UINT k; for (k = 0; k < n; k++) dst[k] = rdstage[k]; }
            dst  += n;
            got  += (long)n;
            want -= (long)n;
            if (n < chunk)
                break;              /* short read: end of file reached */
        }
        if (r != DOS_EIO)
            r = got;
        break;
    }

    case DOS_READ_RAW: {
        /* The unstaged path, kept only to reproduce and measure the short count. Everything it
         * prints comes from DOS-owned memory, so the program under test is not perturbed --
         * instrumenting the PROGRAM is what moved the symptom last time. */
        long h    = (long)regs[R_D1];
        char *dst = (char *)regs[R_A0];
        long want = (long)regs[R_D2];
        UINT n = 0;
        FRESULT fr;

        if (!valid(h)) { r = DOS_EBADHANDLE; break; }

        con_puts("\r\n  [raw dst=");  con_puthex32((unsigned long)dst);
        con_puts(" want=");            con_puthex32((unsigned long)want);
        con_puts(" fptr=");            con_puthex32((unsigned long)files[h].fptr);
        con_puts(" size=");            con_puthex32((unsigned long)files[h].obj.objsize);

        fr = f_read(&files[h], dst, (UINT)want, &n);

        con_puts(" | fr=");            con_puthex8((unsigned char)fr);
        con_puts(" n=");               con_puthex32((unsigned long)n);
        con_puts(" fptr'=");           con_puthex32((unsigned long)files[h].fptr);
        con_puts(" size'=");           con_puthex32((unsigned long)files[h].obj.objsize);
        con_puts("]\r\n");

        r = (fr == FR_OK) ? (long)n : DOS_EIO;
        break;
    }
    case DOS_CLOSE: {
        long h = (long)regs[R_D1];
        if (!valid(h)) { r = DOS_EBADHANDLE; break; }
        f_close(&files[h]);
        in_use[h] = 0;
        r = 0;
        break;
    }
    case DOS_SIZE: {
        long h = (long)regs[R_D1];
        if (!valid(h)) { r = DOS_EBADHANDLE; break; }
        r = (long)f_size(&files[h]);
        break;
    }
    case DOS_ARGS:
        regs[R_A0] = (unsigned long)prog_args;   /* for assembly callers */
        r = (long)prog_args;                     /* and in d0, so C can use the return value */
        break;
    default:
        break;
    }
    regs[R_D0] = (unsigned long)r;
}

/* Close anything a program left open, so a crashed or careless program does not leak handles
 * for the rest of the session. */
void dos_close_all(void)
{
    int i;
    for (i = 0; i < NFILES; i++)
        if (in_use[i]) { f_close(&files[i]); in_use[i] = 0; }
}

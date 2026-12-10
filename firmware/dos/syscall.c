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

#define R_D0 0
#define R_D1 1
#define R_D2 2
#define R_A0 8

#define NFILES 4

static FIL   files[NFILES];
static char  in_use[NFILES];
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
        UINT n = 0;
        long h = (long)regs[R_D1];
        if (!valid(h)) { r = DOS_EBADHANDLE; break; }
        if (f_read(&files[h], (void *)regs[R_A0], (UINT)regs[R_D2], &n) != FR_OK)
            r = DOS_EIO;
        else
            r = (long)n;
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

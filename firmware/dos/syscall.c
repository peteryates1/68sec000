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
extern void dos_run_exit(long status) __attribute__((noreturn));
extern unsigned long run_sp;     /* non-zero while dos_run has a program running */
extern void con_puts(const char *s);

#define R_D0 0
#define R_D1 1
#define R_D2 2
#define R_A0 8

#define NFILES DOS_NFILES

static FIL   files[NFILES];
static char  in_use[NFILES];

/* Reads and writes are staged through a buffer the DOS owns rather than handing FatFs a pointer
 * into the calling program, because the filesystem layer should never see a user pointer:
 * validating it and copying is what lets a future version reject a bad one instead of letting
 * FatFs read or write through it.
 *
 * It was first written as a fix for a short count, and it was never that. The short count, and
 * the crashes with a corrupted PC that followed it, were the SRAM corrupting its own contents
 * when all sixteen outputs switch at once -- fixed in the glue by staggering the byte lanes. With
 * the original strobes the `dos` suite fails every run (a valid handle reported as bad, because
 * in_use[] below sits next to buffers FatFs reads hard); with the stagger it passes every run.
 * See "DOS_READ, closed" in docs/board-notes.md. */
static char  stage[512];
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

/* FatFs's result codes, folded into the few a program can act on. */
static long fr_err(FRESULT fr)
{
    if (fr == FR_OK)
        return 0;
    if (fr == FR_NO_FILE || fr == FR_NO_PATH || fr == FR_INVALID_NAME)
        return DOS_ENOENT;
    if (fr == FR_EXIST)
        return DOS_EEXIST;
    if (fr == FR_DENIED || fr == FR_LOCKED || fr == FR_WRITE_PROTECTED)
        return DOS_EACCES;
    return DOS_EIO;
}

#define DOS_O_ALL (DOS_O_WRITE | DOS_O_CREATE | DOS_O_TRUNC | DOS_O_APPEND)

static long sys_open(const char *path, long mode)
{
    BYTE fa = FA_READ;
    int i;

    if (mode & ~(long)DOS_O_ALL)
        return DOS_EBADCALL;
    if (mode)
        fa |= FA_WRITE;
    if (mode & DOS_O_CREATE)
        fa |= (mode & DOS_O_TRUNC) ? FA_CREATE_ALWAYS : FA_OPEN_ALWAYS;

    for (i = 0; i < NFILES; i++)
        if (!in_use[i]) {
            FRESULT fr = f_open(&files[i], path, fa);
            if (fr != FR_OK)
                return fr_err(fr);
            /* FA_CREATE_ALWAYS already emptied it; without CREATE the file had to exist. */
            if ((mode & DOS_O_TRUNC) && !(mode & DOS_O_CREATE))
                fr = f_truncate(&files[i]);
            if (fr == FR_OK && (mode & DOS_O_APPEND))
                fr = f_lseek(&files[i], f_size(&files[i]));
            if (fr != FR_OK) {
                f_close(&files[i]);
                return fr_err(fr);
            }
            in_use[i] = 1;
            return i;
        }
    return DOS_EMFILE;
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
        r = sys_open((const char *)regs[R_A0], (long)regs[R_D1]);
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
            UINT chunk = (UINT)(want > (long)sizeof stage ? (long)sizeof stage : want);
            if (f_read(&files[h], stage, chunk, &n) != FR_OK) {
                r = DOS_EIO;
                break;
            }
            if (n == 0)
                break;              /* end of file */
            { UINT k; for (k = 0; k < n; k++) dst[k] = stage[k]; }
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
    case DOS_WRITE: {
        long h          = (long)regs[R_D1];
        const char *src = (const char *)regs[R_A0];
        long want       = (long)regs[R_D2];
        long done       = 0;
        FRESULT fr      = FR_OK;

        if (!valid(h)) { r = DOS_EBADHANDLE; break; }
        if (want < 0) { r = DOS_EBADCALL; break; }
        r = want;                       /* remembered, for telling "full" from "asked for 0" */
        while (want > 0) {
            UINT n = 0, k;
            UINT chunk = (UINT)(want > (long)sizeof stage ? (long)sizeof stage : want);
            for (k = 0; k < chunk; k++)
                stage[k] = src[k];
            fr = f_write(&files[h], stage, chunk, &n);
            if (fr != FR_OK)
                break;
            src  += n;
            done += (long)n;
            want -= (long)n;
            if (n < chunk)
                break;                  /* FatFs writes short only when the card is full */
        }
        if (done)
            r = done;                   /* what was written; an error shows on the next call */
        else if (fr != FR_OK)
            r = fr_err(fr);
        else
            r = r ? DOS_ENOSPC : 0;
        break;
    }
    case DOS_SEEK: {
        long h   = (long)regs[R_D1];
        long ofs = (long)regs[R_D2];
        FRESULT fr;

        if (!valid(h)) { r = DOS_EBADHANDLE; break; }
        if (ofs < 0) { r = DOS_EBADCALL; break; }
        fr = f_lseek(&files[h], (FSIZE_t)ofs);
        r = (fr == FR_OK) ? (long)f_tell(&files[h]) : fr_err(fr);
        break;
    }
    case DOS_DELETE:
        r = fr_err(f_unlink((const char *)regs[R_A0]));
        break;
    case DOS_RENAME:
        r = fr_err(f_rename((const char *)regs[R_A0], (const char *)regs[R_D1]));
        break;
    case DOS_MKDIR:
        r = fr_err(f_mkdir((const char *)regs[R_A0]));
        break;
    case DOS_CLOSE: {
        long h = (long)regs[R_D1];
        FRESULT fr;
        if (!valid(h)) { r = DOS_EBADHANDLE; break; }
        fr = f_close(&files[h]);        /* for a written file this is where the data goes out */
        in_use[h] = 0;
        r = fr_err(fr);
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
    case DOS_EXIT:
        if (run_sp)                              /* else the DOS itself called it: refuse */
            dos_run_exit((long)regs[R_D1]);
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

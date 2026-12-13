/* 68sec000 DOS -- a single-tasking shell that runs programs off the SD card.
 *
 * It is a loaded image, not ROM code, and deliberately so: the ROM is 8KB and every change to
 * it costs a Quartus compile, while this is a five-second round trip through the serial loader
 * or a reinstall onto the card. The ROM keeps the jobs only it can do -- bootstrap, the vector
 * table handover, and a monitor to fall back to.
 *
 * Memory:
 *   $000000  vector table, 256 bytes, write-protected in region 0
 *   $101000  this image
 *   $120000  where a program runs: a raw image is loaded here and must link here; a relocatable
 *            one gets its basepage here and its text at $120100, and may use up to $17E000
 *   $17F000  the ROM monitor's variables; the stack grows down from $180000
 */
#include "board.h"
#include "dosabi.h"
#include "sd_spi.h"
#include "lib/fatfs/ff.h"

extern void dos_install_trap(void);
extern void dos_set_args(const char *s);
extern void dos_close_all(void);
extern long dos_run(void *entry, void *arg);   /* syscall.S */
extern void *memset(void *d, int c, unsigned long n);   /* minilibc.c */
extern void *memcpy(void *d, const void *s, unsigned long n);

static FATFS fs;
static FIL   fil, fil2;
static DIR   dir;
static unsigned long last_addr, last_len;   /* the last image `l` took, for `save` */
static FILINFO fno;
static char  line[256];   /* a command line: ar and ld take long ones */
static char  xfer[512];

static const char *skip_spaces(const char *p)
{
    while (*p == ' ' || *p == '\t')
        p++;
    return p;
}

/* Split off the first word in place, returning the rest. A word in double quotes may contain
 * spaces -- long file names can -- and loses its quotes: `copy a.txt "My file.txt"`. */
static char *split(char *p)
{
    if (*p == '"') {
        char *d = p, *q = p + 1;         /* shift the quoted text left over the opening quote */
        while (*q && *q != '"')
            *d++ = *q++;
        if (*q)
            q++;                         /* past the closing quote */
        *d = 0;
        while (*q == ' ' || *q == '\t')
            q++;
        return q;
    }
    while (*p && *p != ' ' && *p != '\t')
        p++;
    if (!*p)
        return p;
    *p++ = 0;
    while (*p == ' ' || *p == '\t')
        p++;
    return p;
}

static int same(const char *a, const char *b)
{
    while (*a && *b) {
        char ca = *a++, cb = *b++;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
        if (ca != cb)
            return 0;
    }
    return !*a && !*b;
}

/* Errors the way a Linux shell prints them -- "cat: x.txt: No such file or directory" -- from
 * FatFs's FRESULT. The uncommon codes keep FatFs's number, which is what a diagnosis needs. */
static void say(const char *cmd, const char *path, const char *why)
{
    con_puts(cmd);
    con_puts(": ");
    if (path && *path) {
        con_puts(path);
        con_puts(": ");
    }
    con_puts(why);
    con_puts("\n");
}

static void err(const char *cmd, const char *path, FRESULT fr)
{
    const char *why = 0;

    if (fr == FR_NO_FILE || fr == FR_NO_PATH)  why = "No such file or directory";
    else if (fr == FR_EXIST)                   why = "File exists";
    else if (fr == FR_DENIED)                  why = "Permission denied";
    else if (fr == FR_LOCKED)                  why = "Device or resource busy";
    else if (fr == FR_INVALID_NAME)            why = "Invalid argument";
    else if (fr == FR_WRITE_PROTECTED)         why = "Read-only file system";
    if (why) {
        say(cmd, path, why);
        return;
    }
    con_puts(cmd);
    con_puts(": ");
    if (path && *path) {
        con_puts(path);
        con_puts(": ");
    }
    con_puts("Input/output error (FatFs ");
    con_putdec((unsigned long)fr);
    con_puts(")\n");
}

static void usage(const char *text)
{
    con_puts("usage: ");
    con_puts(text);
    con_puts("\n");
}

/* 1 for a directory, 0 for a file, -1 if it is not there (FatFs's answer in *frp). The root has
 * no directory entry of its own, so it is answered without asking. */
static int is_dir(const char *path, FRESULT *frp)
{
    FRESULT fr;
    if (!*path || (path[0] == '/' && !path[1]))
        return 1;
    fr = f_stat(path, &fno);
    if (frp)
        *frp = fr;
    if (fr != FR_OK)
        return -1;
    return (fno.fattrib & AM_DIR) ? 1 : 0;
}

/* `to` itself, or -- when it is an existing directory -- to/<the last part of from>, which is
 * what cp and mv do with a directory as the destination. */
static char target[300];
static const char *into_dir(const char *to, const char *from)
{
    const char *base = from, *p;
    char *d = target;

    if (is_dir(to, 0) != 1)
        return to;
    for (p = from; *p; p++)
        if (*p == '/')
            base = p + 1;
    for (p = to; *p && d < target + sizeof target - 2; )
        *d++ = *p++;
    if (d > target && d[-1] != '/')
        *d++ = '/';
    for (p = base; *p && d < target + sizeof target - 1; )
        *d++ = *p++;
    *d = 0;
    return target;
}

static void putdec_right(unsigned long v, int width)
{
    char buf[11];
    int n = 0;
    do {
        buf[n++] = (char)('0' + (v % 10));
        v /= 10;
    } while (v);
    while (width-- > n)
        con_putc(' ');
    while (n--)
        con_putc(buf[n]);
}

/* One line of ls: the size right-aligned, then the name, a directory marked with a slash as
 * ls -F does. Long names never run into anything, because the name comes last. */
static void ls_entry(void)
{
    if (fno.fattrib & AM_DIR)
        con_puts("          ");
    else
        putdec_right((unsigned long)fno.fsize, 10);
    con_puts("  ");
    con_puts(fno.fname);
    if (fno.fattrib & AM_DIR)
        con_putc('/');
    con_puts("\n");
}

/* ls [path] -- a directory's contents; given a file, just that file, as ls does. */
static void cmd_ls(char *path)
{
    FRESULT fr;

    split(path);
    if (!*path)
        path = "/";
    fr = f_opendir(&dir, path);
    if (fr != FR_OK) {
        if (f_stat(path, &fno) == FR_OK)
            ls_entry();
        else
            err("ls", path, fr);
        return;
    }
    for (;;) {
        fr = f_readdir(&dir, &fno);
        if (fr != FR_OK) { err("ls", path, fr); break; }
        if (!fno.fname[0])
            break;
        ls_entry();
    }
    f_closedir(&dir);
}

/* cat <file>... -- each file in turn, as it is: no newline added. */
static void cmd_cat(char *args)
{
    if (!*args) { usage("cat <file>..."); return; }
    while (*args) {
        char *next = split(args);
        FRESULT fr = f_open(&fil, args, FA_READ);
        UINT n, i;

        if (fr != FR_OK) {
            if (is_dir(args, 0) == 1) say("cat", args, "Is a directory");
            else                      err("cat", args, fr);
        } else {
            for (;;) {
                fr = f_read(&fil, xfer, sizeof xfer, &n);
                if (fr != FR_OK) { err("cat", args, fr); break; }
                if (!n)
                    break;
                /* byte by byte: the file is not NUL-terminated, and a raw terminal wants CR LF */
                for (i = 0; i < n; i++) {
                    if (xfer[i] == '\n')
                        con_putc('\r');
                    con_putc(xfer[i]);
                }
            }
            f_close(&fil);
        }
        args = next;
    }
}

/* rm <file>... -- files only; a directory takes rmdir, as on Linux. */
static void cmd_rm(char *args)
{
    if (!*args) { usage("rm <file>..."); return; }
    while (*args) {
        char *next = split(args);
        FRESULT fr;
        int d = is_dir(args, &fr);
        if (d < 0)       err("rm", args, fr);
        else if (d)      say("rm", args, "Is a directory");
        else if ((fr = f_unlink(args)) != FR_OK) err("rm", args, fr);
        args = next;
    }
}

/* rmdir <dir>... -- empty directories only. */
static void cmd_rmdir(char *args)
{
    if (!*args) { usage("rmdir <dir>..."); return; }
    while (*args) {
        char *next = split(args);
        FRESULT fr;
        int d = is_dir(args, &fr);
        if (d < 0)       err("rmdir", args, fr);
        else if (!d)     say("rmdir", args, "Not a directory");
        else if ((fr = f_unlink(args)) == FR_DENIED) say("rmdir", args, "Directory not empty");
        else if (fr != FR_OK) err("rmdir", args, fr);
        args = next;
    }
}

static void cmd_mkdir(char *args)
{
    if (!*args) { usage("mkdir <dir>..."); return; }
    while (*args) {
        char *next = split(args);
        FRESULT fr = f_mkdir(args);
        if (fr == FR_DENIED)   say("mkdir", args, "No space left on device");
        else if (fr != FR_OK)  err("mkdir", args, fr);
        args = next;
    }
}

/* mv <from> <to> -- rename, or move into a directory. Unlike Linux it will not replace an
 * existing file: FAT has no rename that replaces in one step, and deleting the target first
 * would destroy the source when the two names are the same file (a long name and its 8.3
 * alias). So it says "File exists", as mv -n would. */
static void cmd_mv(char *from)
{
    char *to = split(from);
    const char *dest;
    FRESULT fr;

    split(to);
    if (!*from || !*to) { usage("mv <from> <to>"); return; }
    dest = into_dir(to, from);
    fr = f_rename(from, dest);
    if (fr != FR_OK)
        err("mv", fr == FR_EXIST ? dest : from, fr);
}

/* cp <from> <to> -- through the buffer cat uses. The destination is created, or emptied if it
 * exists, or is a directory to copy into; a file copied onto itself is refused by FatFs's lock. */
static void cmd_cp(char *from)
{
    char *to = split(from);
    const char *dest;
    FRESULT fr;
    UINT n, w;

    split(to);
    if (!*from || !*to) { usage("cp <from> <to>"); return; }
    fr = f_open(&fil, from, FA_READ);
    if (fr != FR_OK) {
        if (is_dir(from, 0) == 1) say("cp", from, "Is a directory");
        else                      err("cp", from, fr);
        return;
    }
    dest = into_dir(to, from);
    fr = f_open(&fil2, dest, FA_WRITE | FA_CREATE_ALWAYS);
    if (fr != FR_OK) { err("cp", dest, fr); f_close(&fil); return; }
    for (;;) {
        fr = f_read(&fil, xfer, sizeof xfer, &n);
        if (fr != FR_OK) { err("cp", from, fr); break; }
        if (!n)
            break;
        fr = f_write(&fil2, xfer, n, &w);
        if (fr != FR_OK) { err("cp", dest, fr); break; }
        if (w < n) { say("cp", dest, "No space left on device"); break; }
    }
    f_close(&fil);
    fr = f_close(&fil2);
    if (fr != FR_OK)
        err("cp", dest, fr);
}

static unsigned long get32(const unsigned char *p)
{
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
           ((unsigned long)p[2] << 8) | p[3];
}

/* Load a relocatable program -- an Atari executable, laid out in dosabi.h -- from `fil`, whose
 * first DOS_PRG_HDR bytes are already in `hdr`. Returns its basepage, or 0 having said why not.
 *
 * The fixup list is a longword, the offset of the first longword to relocate (0: none), then a
 * byte per further one: the distance from the last, 2 to 254 and even, or 1 for "254 further,
 * relocating nothing", or 0 for the end. It is read in to the space just past the data, where the
 * bss will be cleared over it once it has been applied. */
static struct dos_basepage *load_prg(const char *name, const unsigned char *hdr)
{
    struct dos_basepage *bp = (struct dos_basepage *)DOS_TPA_BASE;
    unsigned char *text = (unsigned char *)DOS_TPA_BASE + sizeof *bp;
    unsigned long room = DOS_TPA_END - (unsigned long)text;
    unsigned long fsize = f_size(&fil);
    unsigned long tlen = get32(hdr + 2), dlen = get32(hdr + 6), blen = get32(hdr + 10);
    unsigned long slen = get32(hdr + 14), img = tlen + dlen, fixlen, off;
    unsigned char *f, *end;
    FRESULT fr;
    UINT n;

    if (!tlen || (tlen | dlen) & 1 || tlen > fsize || dlen > fsize || slen > fsize ||
        DOS_PRG_HDR + img + slen > fsize) {
        say(name, 0, "Exec format error");
        return 0;
    }
    fixlen = fsize - (DOS_PRG_HDR + img + slen);
    if (img > room || blen > room - img || fixlen > room - img) {
        say(name, 0, "Cannot allocate memory");
        return 0;
    }
    fr = f_read(&fil, text, (UINT)img, &n);
    if (fr == FR_OK && n != img)
        fr = FR_INT_ERR;
    f = text + img;
    if (fr == FR_OK && fixlen)
        fr = f_lseek(&fil, DOS_PRG_HDR + img + slen);
    if (fr == FR_OK && fixlen)
        fr = f_read(&fil, f, (UINT)fixlen, &n);
    if (fr != FR_OK) { err(name, 0, fr); return 0; }

    /* absflag (the header's last word) non-zero means no fixups; TOS ignores it and so do we
     * whenever there is a list, but an absent list is only valid with it set or a 0 offset. */
    end = f + fixlen;
    off = fixlen >= 4 ? get32(f) : 0;
    f += 4;
    while (off) {
        unsigned c;
        if (off & 1 || img < 4 || off > img - 4) {
            say(name, 0, "Exec format error (a fixup outside the program)");
            return 0;
        }
        *(unsigned long *)(text + off) += (unsigned long)text;
        do {
            if (f >= end) {
                say(name, 0, "Exec format error (the fixup list has no end)");
                return 0;
            }
            c = *f++;
            if (c == 1)
                off += 254;
        } while (c == 1);
        if (c & 1) {
            say(name, 0, "Exec format error (an odd fixup)");
            return 0;
        }
        off = c ? off + c : 0;
    }
    memset(text + img, 0, blen);

    memset(bp, 0, sizeof *bp);
    bp->p_lowtpa = (unsigned long)bp;
    bp->p_hitpa  = DOS_TPA_END;
    bp->p_tbase  = (unsigned long)text;
    bp->p_tlen   = tlen;
    bp->p_dbase  = (unsigned long)text + tlen;
    bp->p_dlen   = dlen;
    bp->p_bbase  = (unsigned long)text + img;
    bp->p_blen   = blen;
    return bp;
}

/* Copy the arguments into a basepage's command line, as TOS did: a length byte, then the text. */
static void set_cmdlin(struct dos_basepage *bp, const char *args)
{
    int i;
    for (i = 0; args[i] && i < (int)sizeof bp->p_cmdlin - 2; i++)
        bp->p_cmdlin[i + 1] = args[i];
    bp->p_cmdlin[0] = (char)i;
    bp->p_cmdlin[i + 1] = 0;
}

/* Anything that is not a built-in is a program, then its arguments, as a Linux shell takes them,
 * with /bin standing in for the whole of PATH. A bare name is looked for in /bin and nowhere else;
 * a name with a slash in it is a path, run as given -- so a program at the root is ./name, as on
 * Linux, and a stray file at the root can never stand in for one in /bin. The "./" itself is
 * dropped because there is no current directory: every path starts at the root.
 *
 * Two kinds of program, told apart by their first word as Linux tells an ELF file from a script:
 * a relocatable one (dosabi.h), which may be linked anywhere, and a raw image, which is read in
 * whole at $120000 and must have been linked there. Either is CALLED, through dos_run, so an
 * `rts` comes back here -- the contract the ROM monitor's G uses as well -- and so does DOS_EXIT. */
static void run_program(const char *name, const char *args)
{
    const char *path = name, *p;
    unsigned char hdr[DOS_PRG_HDR];
    struct dos_basepage *bp;
    int bare = 1;
    FRESULT fr;
    UINT n;

    for (p = name; *p; p++)
        if (*p == '/')
            bare = 0;
    if (bare) {
        char *d = target;
        for (p = "bin/"; *p; )
            *d++ = *p++;
        for (p = name; *p && d < target + sizeof target - 1; )
            *d++ = *p++;
        *d = 0;
        path = target;
    } else if (path[0] == '.' && path[1] == '/') {
        path += 2;
    }
    fr = f_open(&fil, path, FA_READ);
    if (fr == FR_NO_FILE || fr == FR_NO_PATH || fr == FR_INVALID_NAME) {
        if (bare)                       say(name, 0, "command not found");
        else if (is_dir(path, 0) == 1)  say(name, 0, "Is a directory");
        else                            say(name, 0, "No such file or directory");
        return;
    }
    if (fr != FR_OK) { err(name, 0, fr); return; }
    fr = f_read(&fil, hdr, sizeof hdr, &n);
    if (fr != FR_OK) { f_close(&fil); err(name, 0, fr); return; }

    if (n == sizeof hdr && hdr[0] == (DOS_PRG_MAGIC >> 8) && hdr[1] == (DOS_PRG_MAGIC & 0xFF)) {
        bp = load_prg(name, hdr);
        f_close(&fil);
        if (!bp)
            return;
        set_cmdlin(bp, args);
        dos_set_args(args);
        dos_run((void *)bp->p_tbase, bp);
    } else {
        if (!n) { f_close(&fil); say(name, 0, "empty file"); return; }
        memcpy((void *)DOS_PROG_BASE, hdr, n);
        fr = FR_OK;
        if (n == sizeof hdr)
            fr = f_read(&fil, (char *)DOS_PROG_BASE + n, (UINT)(DOS_PROG_MAX - n), &n);
        f_close(&fil);
        if (fr != FR_OK) { err(name, 0, fr); return; }
        dos_set_args(args);
        dos_run((void *)DOS_PROG_BASE, 0);
    }
    dos_close_all();
    dos_set_args("");
}

/* Parse a hex number, advancing the cursor. Returns the digit count, so zero means "no number
 * here" -- the same convention the ROM monitor uses. */
static int parsehex(const char **pp, unsigned long *out)
{
    const char *p = skip_spaces(*pp);
    unsigned long v = 0;
    int n = 0;
    for (;; p++) {
        char c = *p;
        int d;
        if (c >= '0' && c <= '9')      d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else break;
        v = (v << 4) | (unsigned long)d;
        if (++n == 8)
            { p++; break; }
    }
    *pp = p;
    *out = v;
    return n;
}

/* l <addr> <len> -- take a raw image over the serial line, exactly the protocol the ROM
 * monitor's L command speaks: both parameters on the command line and validated before the
 * board says READY, then <len> raw bytes and a 32-bit big-endian rotate-then-add checksum.
 *
 * Having it here as well as in the ROM is what makes the DOS self-sufficient for development:
 * this is how a program gets to $120000 without the card, and `save` then puts it on the card.
 * And because the prompt also ends in "> ", tools/m68kload.py drives the DOS without knowing the
 * difference.
 *
 * The receive loop does not echo, for the same reason the ROM's does not: 115200 baud is a byte
 * every 87us, 543 clocks at 6.25MHz, and the UART has one byte of buffering and no overrun flag.
 */
static void cmd_load(const char *args)
{
    unsigned long addr, len, sum = 0, want = 0, i;
    unsigned char *p;

    if (!parsehex(&args, &addr) || !parsehex(&args, &len) || !len) {
        usage("l <addr> <len>");
        return;
    }
    if (addr < 0x101000UL || addr + len > 0x17F000UL) {
        say("l", 0, "range: must fit inside 101000..17F000");
        return;
    }

    con_puts("READY\n");
    p = (unsigned char *)addr;
    for (i = 0; i < len; i++) {
        unsigned char b = (unsigned char)con_getc();
        *p++ = b;
        sum = ((sum << 1) | (sum >> 31)) + b;
    }
    for (i = 0; i < 4; i++)
        want = (want << 8) | (unsigned long)(unsigned char)con_getc();

    con_puts("loaded ");
    con_puthex32(len);
    con_puts(" bytes at ");
    con_puthex32(addr);
    con_puts(" sum ");
    con_puthex32(sum);
    if (sum == want) {
        con_puts(" ok\n");
        last_addr = addr;
        last_len  = len;
    } else {
        con_puts(" MISMATCH -- host said ");
        con_puthex32(want);
        con_puts("\n");
    }
}

/* save <file> [<addr> <len>] -- write memory to a file. With no address it writes the last
 * image `l` took, so a program that arrived over the serial line goes onto the card in one more
 * step: `l 120000 324`, then `save cat.bin`, and from then on `cat.bin`. */
static void cmd_save(char *name)
{
    const char *p = split(name);
    unsigned long addr = last_addr, len = last_len;
    FRESULT fr;
    UINT w = 0;

    if (*p && (!parsehex(&p, &addr) || !parsehex(&p, &len))) {
        usage("save <file> [<addr> <len>]");
        return;
    }
    if (!*name || !len) {
        usage("save <file> [<addr> <len>] -- with no address, the last image l took");
        return;
    }
    if (addr < 0x100000UL || addr + len > 0x180000UL || addr + len < addr) {
        say("save", 0, "range: must be inside the SRAM, 100000..180000");
        return;
    }
    fr = f_open(&fil, name, FA_WRITE | FA_CREATE_ALWAYS);
    if (fr != FR_OK) { err("save", name, fr); return; }
    fr = f_write(&fil, (const void *)addr, (UINT)len, &w);
    if (fr != FR_OK)  err("save", name, fr);
    else if (w < len) say("save", name, "No space left on device");
    fr = f_close(&fil);
    if (fr != FR_OK) { err("save", name, fr); return; }
    con_puts("saved ");
    con_putdec((unsigned long)w);
    con_puts(" bytes from ");
    con_puthex32(addr);
    con_puts("\n");
}

/* go [<addr>] [args] -- call a program already in memory, default $120000. The counterpart to
 * `l`: load then go, without the card being involved. */
static void cmd_go(const char *args)
{
    unsigned long addr = DOS_PROG_BASE;
    const char *p = args;

    if (parsehex(&p, &addr) == 0)
        addr = DOS_PROG_BASE;
    if (addr < 0x101000UL || addr >= 0x17F000UL) {
        say("go", 0, "range: must be inside 101000..17F000");
        return;
    }
    dos_set_args(skip_spaces(p));
    dos_run((void *)addr, 0);
    dos_close_all();
    dos_set_args("");
}

static void cmd_help(void)
{
    con_puts("  ls [path]               list a directory\n"
             "  cat <file>...           print files\n"
             "  cp <from> <to>          copy a file (into <to> if it is a directory)\n"
             "  mv <from> <to>          rename or move (into <to> if it is a directory)\n"
             "  rm <file>...            delete files\n"
             "  mkdir <dir>...          make directories\n"
             "  rmdir <dir>...          remove empty directories\n"
             "  df                      card size and free space\n"
             "  free                    memory map\n"
             "  <program> [args]        run a program: a bare name from /bin, or a path\n"
             "  l <addr> <len>          take a raw image over the serial line\n"
             "  go [addr] [args]        call a program already in memory (default $120000)\n"
             "  save <file> [addr len]  write memory to a file (default: what l took)\n"
             "  exit                    back to the ROM monitor\n"
             "  help                    this\n"
             "  Names with spaces go in double quotes.\n");
}

static void cmd_free(void)
{
    con_puts("  $000000  vector table, 256 bytes, write-protected\n"
             "  $101000  this DOS\n"
             "  $120000  programs: ");
    con_putdec(DOS_PROG_MAX / 1024);
    con_puts("KB raw, or ");
    con_putdec((DOS_TPA_END - DOS_TPA_BASE) / 1024);
    con_puts("KB relocatable\n"
             "  $17F000  monitor variables; stack grows down from $180000\n");
}

/* df -- the card, laid out as df -m does. The first call after mounting a card whose FSInfo
 * sector holds no free count scans the whole FAT, which takes minutes; FatFs keeps the count
 * from then on. */
static void cmd_df(void)
{
    static const char *const kind[] = { "?", "FAT12", "FAT16", "FAT32", "exFAT" };
    FATFS *pfs;
    DWORD fre;
    unsigned long total, avail, used;
    FRESULT fr = f_getfree("", &fre, &pfs);

    if (fr != FR_OK) { err("df", 0, fr); return; }
    total = ((unsigned long)(pfs->n_fatent - 2) * pfs->csize) / 2048UL;
    avail = ((unsigned long)fre * pfs->csize) / 2048UL;
    used  = total - avail;
    con_puts("Filesystem  Type    1M-blocks   Used  Available  Use%  Mounted on\n"
             "sd0         ");
    con_puts(pfs->fs_type <= 4 ? kind[pfs->fs_type] : kind[0]);
    con_puts(" ");
    putdec_right(total, 11);
    putdec_right(used, 7);
    putdec_right(avail, 11);
    putdec_right(total ? (used * 100UL + total - 1) / total : 0, 5);
    con_puts("%  /\n");
}

int main(void)
{
    FRESULT fr;

    con_puts("\n68sec000 DOS\n");

    if (!sd_present()) { con_puts("no card in the slot\n"); return 1; }
    fr = f_mount(&fs, "", 1);
    if (fr != FR_OK) { err("mount", 0, fr); return 1; }

    dos_install_trap();
    con_puts("TRAP #1 installed; help lists the commands\n\n");

    for (;;) {
        char *rest;
        const char *cmd;
        con_puts("A> ");
        if (!con_gets(line, sizeof line))
            continue;
        cmd = skip_spaces(line);
        if (!*cmd)
            continue;
        rest = split((char *)cmd);

        if (same(cmd, "help"))                     cmd_help();
        else if (same(cmd, "ls"))                  cmd_ls(rest);
        else if (same(cmd, "cat"))                 cmd_cat(rest);
        else if (same(cmd, "cp"))                  cmd_cp(rest);
        else if (same(cmd, "mv"))                  cmd_mv(rest);
        else if (same(cmd, "rm"))                  cmd_rm(rest);
        else if (same(cmd, "mkdir"))               cmd_mkdir(rest);
        else if (same(cmd, "rmdir"))               cmd_rmdir(rest);
        else if (same(cmd, "df"))                  cmd_df();
        else if (same(cmd, "free"))                cmd_free();
        else if (same(cmd, "l"))                   cmd_load(rest);
        else if (same(cmd, "go"))                  cmd_go(rest);
        else if (same(cmd, "save"))                cmd_save(rest);
        else if (same(cmd, "exit"))                break;
        else                                       run_program(cmd, rest);
    }

    con_puts("back to the monitor\n");
    f_mount(0, "", 0);
    return 0;
}

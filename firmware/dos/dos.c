/* 68sec000 DOS -- a single-tasking shell that runs programs off the SD card.
 *
 * It is a loaded image, not ROM code, and deliberately so: the ROM is 8KB and every change to
 * it costs a Quartus compile, while this is a five-second round trip through the serial loader
 * or a reinstall onto the card. The ROM keeps the jobs only it can do -- bootstrap, the vector
 * table handover, and a monitor to fall back to.
 *
 * Memory, all of it fixed rather than relocated (see the README for why):
 *   $000000  vector table, 256 bytes, write-protected in region 0
 *   $101000  this image
 *   $120000  where `run` loads a program, and where programs must link
 *   $17F000  the ROM monitor's variables; the stack grows down from $180000
 */
#include "board.h"
#include "dosabi.h"
#include "sd_spi.h"
#include "lib/fatfs/ff.h"

extern void dos_install_trap(void);
extern void dos_set_args(const char *s);
extern void dos_close_all(void);

static FATFS fs;
static FIL   fil, fil2;
static DIR   dir;
static unsigned long last_addr, last_len;   /* the last image `l` took, for `save` */
static FILINFO fno;
static char  line[128];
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

/* FatFs's FRESULT, in words. Indexed by the code, which runs 0..19. */
static const char *const fr_text[] = {
    "ok", "disk error", "internal error", "card not ready", "no such file", "no such path",
    "invalid name", "denied, or full", "already exists", "invalid object", "write protected",
    "invalid drive", "not mounted", "no filesystem", "mkfs aborted", "timeout", "in use",
    "out of memory", "too many open files", "invalid parameter" };

static void err(const char *what, FRESULT fr)
{
    con_puts(what);
    con_puts(": ");
    if ((unsigned)fr < sizeof fr_text / sizeof fr_text[0])
        con_puts(fr_text[fr]);
    con_puts(" (");
    con_putdec((unsigned long)fr);
    con_puts(")\n");
}

static void cmd_dir(char *path)
{
    FRESULT fr;
    unsigned long files = 0, bytes = 0;

    split(path);
    if (!*path)
        path = "/";
    fr = f_opendir(&dir, path);
    if (fr != FR_OK) { err("dir", fr); return; }
    for (;;) {
        fr = f_readdir(&dir, &fno);
        if (fr != FR_OK) { err("dir", fr); break; }
        if (!fno.fname[0])
            break;
        con_puts("  ");
        con_puts(fno.fname);
        {   /* pad the name out so the sizes line up without a printf */
            int n = 0;
            const char *q = fno.fname;
            while (*q++) n++;
            con_puts("  ");                       /* at least two spaces, for long names */
            for (n += 2; n < 16; n++) con_putc(' ');
        }
        if (fno.fattrib & AM_DIR) {
            con_puts("<DIR>");
        } else {
            con_putdec((unsigned long)fno.fsize);
            files++;
            bytes += (unsigned long)fno.fsize;
        }
        con_puts("\n");
    }
    f_closedir(&dir);
    con_puts("  ");
    con_putdec(files);
    con_puts(" file(s), ");
    con_putdec(bytes);
    con_puts(" bytes\n");
}

static void cmd_type(char *path)
{
    FRESULT fr;
    UINT n;

    split(path);
    if (!*path) { con_puts("type <file>\n"); return; }
    fr = f_open(&fil, path, FA_READ);
    if (fr != FR_OK) { err(path, fr); return; }
    for (;;) {
        fr = f_read(&fil, xfer, sizeof xfer, &n);
        if (fr != FR_OK) { err(path, fr); break; }
        if (!n)
            break;
        {   /* write it out byte by byte: the file is not NUL-terminated, and con_puts
             * translates \n to CR LF which a raw terminal wants */
            UINT i;
            for (i = 0; i < n; i++) {
                if (xfer[i] == '\n')
                    con_putc('\r');
                con_putc(xfer[i]);
            }
        }
    }
    f_close(&fil);
    con_puts("\n");
}

static void cmd_del(char *path)
{
    FRESULT fr;
    split(path);
    if (!*path) { con_puts("del <file or empty directory>\n"); return; }
    fr = f_unlink(path);
    if (fr != FR_OK) err(path, fr);
}

static void cmd_md(char *path)
{
    FRESULT fr;
    split(path);
    if (!*path) { con_puts("md <directory>\n"); return; }
    fr = f_mkdir(path);
    if (fr != FR_OK) err(path, fr);
}

static void cmd_ren(char *from)
{
    char *to = split(from);
    FRESULT fr;
    split(to);
    if (!*from || !*to) { con_puts("ren <old> <new>\n"); return; }
    fr = f_rename(from, to);
    if (fr != FR_OK) err(from, fr);
}

/* copy <from> <to> -- through the buffer `type` uses. The destination is created, or emptied if
 * it exists; copying a file onto itself is refused by FatFs's lock ("in use"). */
static void cmd_copy(char *from)
{
    char *to = split(from);
    unsigned long total = 0;
    FRESULT fr;
    UINT n, w;

    split(to);
    if (!*from || !*to) { con_puts("copy <from> <to>\n"); return; }
    fr = f_open(&fil, from, FA_READ);
    if (fr != FR_OK) { err(from, fr); return; }
    fr = f_open(&fil2, to, FA_WRITE | FA_CREATE_ALWAYS);
    if (fr != FR_OK) { err(to, fr); f_close(&fil); return; }
    for (;;) {
        fr = f_read(&fil, xfer, sizeof xfer, &n);
        if (fr != FR_OK) { err(from, fr); break; }
        if (!n)
            break;
        fr = f_write(&fil2, xfer, n, &w);
        if (fr != FR_OK) { err(to, fr); break; }
        total += w;
        if (w < n) { con_puts("card full\n"); break; }
    }
    f_close(&fil);
    fr = f_close(&fil2);
    if (fr != FR_OK) err(to, fr);
    con_putdec(total);
    con_puts(" bytes\n");
}

/* Load a program and call it. A called program rather than a jumped-to one, so an `rts` comes
 * back here -- the same contract the ROM monitor's G command uses, and the reason the demo
 * images work unchanged under both. */
static void cmd_run(const char *path, const char *args)
{
    FRESULT fr;
    UINT n;

    if (!*path) { con_puts("run <file> [args]\n"); return; }
    fr = f_open(&fil, path, FA_READ);
    if (fr != FR_OK) { err(path, fr); return; }
    fr = f_read(&fil, (void *)DOS_PROG_BASE, (UINT)DOS_PROG_MAX, &n);
    f_close(&fil);
    if (fr != FR_OK) { err(path, fr); return; }
    if (!n) { con_puts("empty file\n"); return; }

    dos_set_args(args);
    ((void (*)(void))DOS_PROG_BASE)();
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
        con_puts("l <addr> <len>\n");
        return;
    }
    if (addr < 0x101000UL || addr + len > 0x17F000UL) {
        con_puts("range: must fit inside 101000..17F000\n");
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
 * step: `l 120000 324`, then `save cat.bin`, and from then on `run cat.bin`. */
static void cmd_save(char *name)
{
    const char *p = split(name);
    unsigned long addr = last_addr, len = last_len;
    FRESULT fr;
    UINT w = 0;

    if (*p && (!parsehex(&p, &addr) || !parsehex(&p, &len))) {
        con_puts("save <file> [<addr> <len>]\n");
        return;
    }
    if (!*name || !len) {
        con_puts("save <file> [<addr> <len>] -- with no address, the last image l took\n");
        return;
    }
    if (addr < 0x100000UL || addr + len > 0x180000UL || addr + len < addr) {
        con_puts("range: must be inside the SRAM, 100000..180000\n");
        return;
    }
    fr = f_open(&fil, name, FA_WRITE | FA_CREATE_ALWAYS);
    if (fr != FR_OK) { err(name, fr); return; }
    fr = f_write(&fil, (const void *)addr, (UINT)len, &w);
    if (fr != FR_OK) err(name, fr);
    else if (w < len) con_puts("card full\n");
    fr = f_close(&fil);
    if (fr != FR_OK) { err(name, fr); return; }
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
        con_puts("range\n");
        return;
    }
    dos_set_args(skip_spaces(p));
    ((void (*)(void))addr)();
    dos_close_all();
    dos_set_args("");
}

static void cmd_help(void)
{
    con_puts("  dir [path]              list a directory\n"
             "  type <file>             print a file\n"
             "  run <file> [args]       load a program from the card and call it\n"
             "  l <addr> <len>          take a raw image over the serial line\n"
             "  go [addr] [args]        call a program already in memory (default $120000)\n"
             "  save <file> [addr len]  write memory to a file (default: what l took)\n"
             "  copy <from> <to>        copy a file\n"
             "  ren <old> <new>         rename or move\n"
             "  del <path>              delete a file or an empty directory\n"
             "  md <dir>                make a directory\n"
             "  free                    memory map\n"
             "  bye                     back to the ROM monitor\n"
             "  ?                       this\n"
             "  A name with spaces goes in double quotes.\n");
}

static void cmd_free(void)
{
    con_puts("  $000000  vector table, 256 bytes, write-protected\n"
             "  $101000  this DOS\n"
             "  $120000  programs, ");
    con_putdec(DOS_PROG_MAX / 1024);
    con_puts("KB\n"
             "  $17F000  monitor variables; stack grows down from $180000\n"
             "  card     ");
    con_putdec(sd_capacity_blocks() / 2048);
    con_puts(" MB, FAT type ");
    con_putdec((unsigned long)fs.fs_type);
    con_puts(", cluster ");
    con_putdec((unsigned long)fs.csize * 512);
    con_puts(" bytes\n");
}

int main(void)
{
    FRESULT fr;

    con_puts("\n68sec000 DOS\n");

    if (!sd_present()) { con_puts("no card in the slot\n"); return 1; }
    fr = f_mount(&fs, "", 1);
    if (fr != FR_OK) { err("mount", fr); return 1; }

    dos_install_trap();
    con_puts("TRAP #1 installed; ? for help\n\n");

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

        if (same(cmd, "?") || same(cmd, "help"))   cmd_help();
        else if (same(cmd, "dir"))                 cmd_dir(rest);
        else if (same(cmd, "type") || same(cmd, "cat")) cmd_type(rest);
        else if (same(cmd, "run"))                 { char *p = rest; char *a = split(p);
                                                     cmd_run(p, a); }
        else if (same(cmd, "l") || same(cmd, "load")) cmd_load(rest);
        else if (same(cmd, "go"))                  cmd_go(rest);
        else if (same(cmd, "save"))                cmd_save(rest);
        else if (same(cmd, "copy"))                cmd_copy(rest);
        else if (same(cmd, "ren") || same(cmd, "rename")) cmd_ren(rest);
        else if (same(cmd, "del") || same(cmd, "rm"))     cmd_del(rest);
        else if (same(cmd, "md") || same(cmd, "mkdir"))   cmd_md(rest);
        else if (same(cmd, "free"))                cmd_free();
        else if (same(cmd, "bye"))                 break;
        else { con_puts("unknown: "); con_puts(cmd); con_puts("\n"); }
    }

    con_puts("back to the monitor\n");
    f_mount(0, "", 0);
    return 0;
}

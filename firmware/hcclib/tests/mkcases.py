#!/usr/bin/env python3
"""Make the tables the hcclib tests check against, every value computed exactly here.

    mkcases.py lib > cases.h      for libtest.c: long arithmetic as C defines it, printf's output
                                  for 16-bit ints and FFP floats, and strtod's results (Python's %
                                  formatting rounds the exact value to nearest, ties to even, as
                                  glibc's printf does)
    mkcases.py fp > fpcases.h     for ffptest.c: FFP arithmetic, comparison and conversion, each
                                  result the exact one rounded to nearest, ties to even
"""
from fractions import Fraction as F
import random, sys

def ffp(x):
    """The FFP float nearest x (ties to even); the largest float past the top, 0 below the bottom."""
    x = F(x)
    if x == 0:
        return 0
    s = 0x80 if x < 0 else 0
    x = abs(x)
    e = x.numerator.bit_length() - x.denominator.bit_length()
    while x >= F(2) ** e:
        e += 1
    while x < F(2) ** e / 2:
        e -= 1
    m = x / F(2) ** e * 2 ** 24
    q = m.numerator // m.denominator
    r = m - q
    if r > F(1, 2) or (r == F(1, 2) and q & 1):
        q += 1
    if q == 2 ** 24:
        q, e = 2 ** 23, e + 1
    if e + 64 > 127:
        return 0xffffff7f | s
    if e + 64 < 0:
        return 0
    return (q << 8) | s | (e + 64)

def val(b):
    v = F(b >> 8, 2 ** 24) * F(2) ** ((b & 0x7f) - 64)
    return -v if b & 0x80 else v

def hx(v):
    return "0x%08xL" % (v & 0xffffffff)

def cstr(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'

def trunc_div(a, b):
    q = abs(a) // abs(b)
    return q if (a < 0) == (b < 0) else -q

def s32(v):
    v &= 0xffffffff
    return v - (1 << 32) if v & 0x80000000 else v

out = []
w = out.append
rnd = random.Random(68000)
which = sys.argv[1] if len(sys.argv) > 1 else "lib"

if which == "fp":
    MAXF = 0xffffff7f
    def fop(a, b, op):
        x, y = val(a), val(b)
        if op == "/" and y == 0:
            return MAXF | ((a ^ b) & 0x80)
        return ffp({"+": x + y, "-": x - y, "*": x * y, "/": x / y if y else 0}[op])
    def rfloat(lo=-40, hi=40):
        m = rnd.getrandbits(23) | 0x800000
        return (m << 8) | (rnd.getrandbits(1) << 7) | (64 + rnd.randint(lo, hi))
    one = ffp(1)
    pairs = [(rfloat(), rfloat()) for _ in range(40)]
    pairs += [(rfloat(-60, 60), rfloat(-60, 60)) for _ in range(10)]
    for d in (0, 1, 2, 23, 24, 25, 26, 30, 31, 32, 40):        # exponents d apart
        a = rfloat(-5, 5)
        b = (rfloat(-5, 5) & ~0x7f) | ((a & 0x7f) - d)
        pairs.append((a, b))
        pairs.append((a, b ^ 0x80))
    a = rfloat(0, 0); pairs.append((a, a ^ 0x80))               # equal and opposite
    for m in (0x800000, 0x800001, 0xffffff, 0xfffffe):          # exact ties both ways
        a = (m << 8) | 0x41
        pairs.append((a, ffp(F(1, 2 ** 24))))
        pairs.append((a, ffp(F(1, 2 ** 24)) | 0x80))
    pairs += [(ffp(3), ffp(F(1, 3))), (ffp(10), ffp(F(1, 10))), (ffp(F(1, 3)), ffp(3)),
              (0xffffff7f, ffp(2)), (0xffffff7f, 0xffffff7f), (0x80000000, 0x80000000),
              (ffp(F(1, 2 ** 60)), ffp(F(1, 2 ** 10))), (0, ffp(5)), (ffp(5), 0), (0, 0),
              (0x80, ffp(1)), (ffp(-7), 0x80), (ffp(1), ffp(-1)), (0xffffff7f, 0xffffffff),
              (ffp(F(2 ** 24 - 1)), ffp(F(2 ** 24 + 1, 2 ** 24))), (ffp(-2), ffp(-3))]
    w("static long fpt[] = {")
    for a, b in pairs:
        x, y = val(a), val(b)
        c = (x > y) - (x < y)
        w("\t%s, %s, %s, %s, %s, %s, %d," % (hx(a), hx(b), hx(fop(a, b, "+")), hx(fop(a, b, "-")),
                                            hx(fop(a, b, "*")), hx(fop(a, b, "/")), c))
    w("};")
    longs = [0, 1, -1, 2, 3, 100, -100, 32767, -32768, 65535, 16777215, 16777216, 16777217,
             16777219, 33554435, -16777217, 0x7fffffff, -0x80000000, 123456789, -987654321,
             0x40000040, 0x40000041, 0x400000c0]
    w("static long ltof[] = {")
    for l in longs:
        w("\t%s, %s," % (hx(l), hx(ffp(l))))
    w("};")
    def ftol(b):
        v = val(b)
        t = int(v) if v >= 0 else -int(-v)
        return max(-2 ** 31, min(2 ** 31 - 1, t))
    fl = [0, ffp(1), ffp(-1), ffp(F(1, 2)), ffp(F(-1, 2)), ffp(F(5, 2)), ffp(F(-5, 2)),
          ffp(F(99999, 100)), ffp(2 ** 31), ffp(-2 ** 31), ffp(2 ** 32), ffp(-2 ** 33),
          ffp(16777215), ffp(-123456), ffp(F(1, 10 ** 10)), 0xffffff7f, 0xffffffff,
          ffp(2 ** 30 + 2 ** 7), ffp(F(32767)), ffp(F(-32768))]
    w("static long ftol[] = {")
    for b in fl:
        w("\t%s, %s," % (hx(b), hx(ftol(b))))
    w("};")
    # chains, run the same way here: Newton's square root of 2, and the sum of 1/i
    x, two, half = one, ffp(2), ffp(F(1, 2))
    for _ in range(6):
        x = fop(fop(x, fop(two, x, "/"), "+"), half, "*")
    s_ = 0
    for i in range(1, 101):
        s_ = fop(s_, fop(one, ffp(i), "/"), "+")
    p_ = one
    for i in range(1, 16):
        p_ = fop(p_, ffp(i), "*")
    w("static long chains[] = { %s, %s, %s };" % (hx(x), hx(s_), hx(p_)))
    print("/* Made by mkcases.py fp: the tables ffptest.c checks FFP arithmetic against. */")
    print("\n".join(out))
    sys.exit(0)

# signed long *, / and %
edge = [0, 1, -1, 2, -2, 7, -7, 10, 65535, 65536, -65536, 0x7fffffff, -0x80000000, 0x12345678,
        -0x12345678, 100000, -100000, 0x10000001, 3, 46341]
pairs = [(a, b) for a in edge for b in edge if b != 0 and not (a == -0x80000000 and b == -1)]
pairs = rnd.sample(pairs, 50) + [(s32(rnd.getrandbits(32)), s32(rnd.getrandbits(rnd.choice([8, 17, 24, 32])) or 1)) for _ in range(30)]
w("static long smath[] = {")
for a, b in pairs:
    q = trunc_div(a, b)
    w("\t%s, %s, %s, %s, %s," % (hx(a), hx(b), hx(s32(a * b)), hx(q), hx(a - q * b)))
w("};")
# unsigned long *, / and %
uedge = [0, 1, 2, 10, 65535, 65536, 0xffffffff, 0x80000000, 0x7fffffff, 0xfffffffe, 0x10000,
         0x12345678, 0xdeadbeef, 0x1ffff, 3]
upairs = [(a, b) for a in uedge for b in uedge if b]
upairs = rnd.sample(upairs, 50) + [(rnd.getrandbits(32), rnd.getrandbits(rnd.choice([8, 16, 17, 31, 32])) or 1) for _ in range(30)]
w("static unsigned long umath[] = {")
for a, b in upairs:
    w("\t%s, %s, %s, %s, %s," % (hx(a), hx(b), hx(a * b), hx(a // b), hx(a % b)))
w("};")

# printf with an int (16 bits), a long, a string
def cint(fmt, v):
    conv = fmt[-1]
    if conv in "uoxX":
        v &= 0xffff
    return fmt.replace("u", "d") % v if conv != "c" else fmt % chr(v)
ints = [("%d", 0), ("%d", 1), ("%d", -1), ("%d", 32767), ("%d", -32768), ("%i", 1234),
        ("%u", -1), ("%u", 40000), ("%x", 255), ("%X", 48879), ("%x", -1), ("%o", 8),
        ("%5d", 42), ("%-5d|", 42), ("%05d", 42), ("%05d", -42), ("%+d", 42), ("% d", 42),
        ("%+d", -42), ("%.3d", 7), ("%8.3d", -7), ("%-8.3d|", 7), ("%#x", 255), ("%#X", 255),
        ("%c", 65), ("%3c", 66), ("%-3c|", 67), ("%x", 0), ("%05d", 0), ("%5d", 0)]
w("static struct icase { char *fmt; int v; char *want; } icases[] = {")
for f, v in ints:
    w("\t{ %s, %d, %s }," % (cstr(f), v, cstr(cint(f, v))))
for f, v, want in [("%.0d", 0, ""), ("%#o", 8, "010"), ("%#o", 0, "0"), ("%#.3o", 8, "010"),
                       ("%#x", 0, "0")]:   # C puts 0x only on a nonzero value; Python says 0x0
    w("\t{ %s, %d, %s }," % (cstr(f), v, cstr(want)))
w("};")
longs = [("%ld", 0), ("%ld", 2147483647), ("%ld", -2147483648), ("%ld", 100000), ("%lu", -1),
         ("%lx", 0xdeadbeef), ("%lX", 0x12345678), ("%lo", 0o17777777777), ("%12ld", -123456789),
         ("%-12ld|", 123456789), ("%012ld", -5), ("%+ld", 70000), ("%#lx", 0xabcdef)]
w("static struct lcase { char *fmt; long v; char *want; } lcases[] = {")
for f, v in longs:
    pv = v & 0xffffffff if f[-1] in "uoxX" else v
    w("\t{ %s, %s, %s }," % (cstr(f), hx(v), cstr(f.replace("l", "").replace("u", "d") % pv)))
w("};")
strs = [("%s", "hello"), ("%10s", "hi"), ("%-10s|", "hi"), ("%.3s", "abcdef"), ("%5.2s|", "abc"),
        ("%s", ""), ("[%s]", "x y")]
w("static struct scase { char *fmt; char *v; char *want; } scases[] = {")
for f, v in strs:
    w("\t{ %s, %s, %s }," % (cstr(f), cstr(v), cstr(f % v)))
w("};")

# printf with a float, passed as its bits: the same 4 bytes on the stack
fvals = [0, 1, -1, F(1, 2), F(1, 10), F(1, 3), F(2, 3), F(123456, 1000), 10 ** 10, F(1, 10 ** 10),
         F(99999, 10000), F(1234, 10 ** 7), 10 ** 18, F(92, 10) * 10 ** 18, F(5, 2), F(7, 2),
         F(1, 8), F(3, 8), F(99995, 1000), 1234567, 16777215, 16777216, F(-3141593, 10 ** 6),
         F(1, 2 ** 64), F(6, 10 ** 20), 999999, F(9999995, 10 ** 7), F(-5, 10 ** 5)]
fmts = ["%f", "%.0f", "%.2f", "%.10f", "%e", "%.3e", "%E", "%g", "%.3g", "%#g", "%G", "%10.3f|",
        "%-10.2f|", "%+f", "%08.3f", "% f", "%.9g", "%#.0f", "%.0e", "%#.0e", "%12.4e|", "%.1f"]
w("static struct fcase { char *fmt; long bits; char *want; } fcases[] = {")
for i, v in enumerate(fvals):
    b = ffp(v)
    for f in (fmts if i < 4 else rnd.sample(fmts, 7)):
        w("\t{ %s, %s, %s }," % (cstr(f), hx(b), cstr(f % float(val(b)))))
w("};")

# atof: the string, the bits it must give, and how much of it is the number
astrs = ["0", "1", "-1", "0.1", "3.14159", "1e10", "1E-10", "  42abc", "1.5e+3", ".5", "5.",
         "123456789", "16777217", "16777219", "16777218.5", "6e-20", "5e-21", "1e19", "9.2233e18",
         "1e-25", "3.141592653589793238462643383279502884197169399375105820974944",
         "0.000000000000000000000000000000000000000000000000000000001e50", "+2.5", "-0",
         "1e", "1e+", "2.5e-3x", "0.1e1", "100000000000000000000000000000000000000000e-30",
         "8388608.5", "8388609.5", "0.333333333333333333333333333333333333333333333333",
         "4.6566128730773925781250e-10", "9.223371e18", "9.22337e18", "7e18"]
w("static struct acase { char *s; long bits; int used; } acases[] = {")
import re
num = re.compile(r"\s*([+-]?(\d+\.?\d*|\.\d+)([eE][+-]?\d+)?)")
for s in astrs:
    m = num.match(s)
    used = m.end() if m else 0
    v = F(m.group(1)) if m else 0
    b = ffp(v)
    if b == 0 or v == 0:
        b = 0
    w("\t{ %s, %s, %d }," % (cstr(s), hx(b), used))
w("};")
print("/* Made by mkcases.py lib: the tables libtest.c checks the library against. */")
print("\n".join(out))

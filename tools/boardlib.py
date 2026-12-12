"""Shared board-driving helpers. The prompt check is the important part: "A> " CONTAINS "> ",
so a naive `until(b"> ")` reports the monitor while the DOS is running -- after which an L
command loads over the running DOS and everything downstream is nonsense. That mistake cost two
test runs, so the check lives here once."""
import os, subprocess, sys, termios, time
sys.path.insert(0, "tools")
from serialio import open_raw, read_available

def dbg(*a):
    r = subprocess.run(["python3","-I","-B","tools/busdbg.py","--port","/dev/ttyUSB0"]+list(a),
                       capture_output=True, text=True)
    return (r.stdout+r.stderr).rstrip()

def send(fd, s):
    for ch in s.encode():
        os.write(fd, bytes([ch])); termios.tcdrain(fd); time.sleep(0.003)

def wr(fd, d):
    mv = memoryview(d)
    while mv:
        try: n = os.write(fd, mv[:64]); mv = mv[n:]
        except BlockingIOError: time.sleep(0.002)

def drain(fd, t=0.8):
    b = bytearray(); end = time.monotonic() + t
    while time.monotonic() < end: b += read_available(fd); time.sleep(0.02)
    return bytes(b)

def until(fd, m, t=25.0):
    b = bytearray(); end = time.monotonic() + t
    while time.monotonic() < end:
        b += read_available(fd)
        if m in b: return bytes(b)
        time.sleep(0.002)
    return bytes(b)

def where(fd):
    """'dos', 'mon' or '?' -- tested in that order, because "A> " ends with "> "."""
    drain(fd, 0.4); send(fd, "\r"); b = drain(fd, 1.5)
    if b.rstrip(b"\x00").endswith(b"A> "): return "dos"
    if b.rstrip(b"\x00").endswith(b"> "):  return "mon"
    return "?"

def to_monitor(fd):
    # The DOS leaves with `exit`; a DOS from before the shell took Linux's names wants `bye`,
    # and one may still be the boot image on a card. Each ignores the other's word.
    words = ["exit", "bye"]
    for i in range(6):
        w = where(fd)
        if w == "mon": return True
        if w == "dos": send(fd, words[i % 2] + "\r"); drain(fd, 1.2)
        else:          drain(fd, 1.0)
    return False

def open_board():
    dbg("run", "--off"); dbg("watch", "--off"); dbg("detach"); time.sleep(0.4)
    fd = open_raw("/dev/ttyUSB0"); drain(fd, 1.0)
    return fd

def load(fd, path, addr, cmd, endm):
    img = open(path, "rb").read(); s = 0
    for b in img: s = (((s << 1) | (s >> 31)) & 0xFFFFFFFF) + b; s &= 0xFFFFFFFF
    send(fd, f"{cmd} {addr} {len(img):X}\r")
    if b"READY" not in until(fd, b"READY", 12): return None
    wr(fd, img); termios.tcdrain(fd)
    wr(fd, bytes([(s>>24)&255,(s>>16)&255,(s>>8)&255,s&255])); termios.tcdrain(fd)
    out = until(fd, endm, 30).decode("latin-1","replace")
    line = next((x.strip() for x in out.split("\r\n") if "sum" in x), "")
    return line if " ok" in line else None


def start_dos(fd, dos="firmware/dos/dos.bin"):
    """Load and start the DOS from the monitor. Returns an error string, or None."""
    if not os.path.exists(dos):
        return f"{dos} does not exist -- run `sbt dosImage`"
    if not load(fd, dos, "101000", "L", b"> "):
        return "the DOS did not load with a verified checksum"
    send(fd, "G 101000\r")
    if b"A> " not in until(fd, b"A> ", 15):
        return "the DOS did not reach its prompt"
    return None

def dos_cmd(fd, c, t=30.0):
    """Type a command at the DOS; return what it printed, without the echo and the next prompt."""
    send(fd, c + "\r")
    out = until(fd, b"A> ", t).decode("latin-1", "replace")
    out = out[:-3] if out.endswith("A> ") else out
    first = out.find("\n")
    return out[first + 1:] if first >= 0 else ""

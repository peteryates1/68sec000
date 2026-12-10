import os, re, subprocess, sys, termios, time
sys.path.insert(0, "tools")
from serialio import open_raw, read_available
def dbg(*a):
    r = subprocess.run(["python3","-I","-B","tools/busdbg.py","--port","/dev/ttyUSB0"]+list(a),
                       capture_output=True, text=True)
    return (r.stdout+r.stderr).rstrip()
def wr(fd, d):
    mv = memoryview(d)
    while mv:
        try: n = os.write(fd, mv[:64]); mv = mv[n:]
        except BlockingIOError: time.sleep(0.002)
def send(fd, s):
    for ch in s.encode():
        os.write(fd, bytes([ch])); termios.tcdrain(fd); time.sleep(0.003)
def until(fd, m, t=25.0):
    b = bytearray(); end = time.monotonic() + t
    while time.monotonic() < end:
        b += read_available(fd)
        if m in b: return bytes(b)
        time.sleep(0.002)
    return bytes(b)
def push(fd, path, addr, cmd):
    img = open(path, "rb").read(); s = 0
    for b in img: s = (((s << 1) | (s >> 31)) & 0xFFFFFFFF) + b; s &= 0xFFFFFFFF
    send(fd, f"{cmd} {addr} {len(img):X}\r"); until(fd, b"READY", 12)
    wr(fd, img); termios.tcdrain(fd)
    wr(fd, bytes([(s>>24)&255,(s>>16)&255,(s>>8)&255,s&255])); termios.tcdrain(fd)
    return until(fd, b"> " if cmd == "L" else b"A> ", 30).decode("latin-1","replace")

dbg("run", "--off"); dbg("watch", "--off"); dbg("detach"); time.sleep(0.4)
fd = open_raw("/dev/ttyUSB0")
end = time.monotonic() + 1.0
while time.monotonic() < end: read_available(fd); time.sleep(0.03)
send(fd, "\r"); until(fd, b"> ", 5)
print("dos:    " + next((x.strip() for x in push(fd, "firmware/dos/dos.bin", "101000", "L").split("\r\n") if "sum" in x), "?"))
send(fd, "G 101000\r"); until(fd, b"A> ", 15)
print("rdtest: " + next((x.strip() for x in push(fd, "firmware/dosapps/rdtest.bin", "120000", "l").split("\r\n") if "sum" in x), "?"))
os.close(fd)

print("### arm a READ watchpoint on vector 3 ($00000C), the address-error vector")
print(dbg("watch", "00000C", "--read"))
print(dbg("detach"))
fd = open_raw("/dev/ttyUSB0")
end = time.monotonic() + 0.8
while time.monotonic() < end: read_available(fd); time.sleep(0.03)
send(fd, "\r"); time.sleep(0.5)
send(fd, "go test.txt\r"); time.sleep(4.0)
b = bytearray(); end = time.monotonic() + 2.0
while time.monotonic() < end: b += read_available(fd); time.sleep(0.03)
os.close(fd)
print("console: " + repr(b.decode("latin-1","replace"))[:200])
print(dbg("state"))
raw = dbg("trace", "--elf", "firmware/dos/dos.elf", "--limit", "1024")
rows = [l for l in raw.splitlines() if re.match(r"\s+\d+ \$[0-9A-F]{6}", l)]
print(f"### {len(rows)} records; last 40 before the vector fetch")
for l in rows[-40:]:
    print(l)

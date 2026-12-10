import os, sys, termios, time
sys.path.insert(0, "tools")
from serialio import open_raw, read_available
fd = open_raw("/dev/ttyUSB0")
end = time.monotonic() + 1.0
while time.monotonic() < end: read_available(fd); time.sleep(0.03)
for s in ("\r", "bye\r"):
    for ch in s.encode():
        os.write(fd, bytes([ch])); termios.tcdrain(fd); time.sleep(0.003)
    b = bytearray(); end = time.monotonic() + 2.5
    while time.monotonic() < end:
        b += read_available(fd); time.sleep(0.02)
    print(repr(b.decode("latin-1","replace"))[:160])
os.close(fd)

#!/usr/bin/env python3
"""Serial helpers for the MC68SEC000 board, over UART1 (a CH340E, so /dev/ttyUSB0
rather than the ttyACM a MCP2221A would give you).

Carried over from the w65c02 project's tools/w65c02load.py, minus that board's
loader protocol -- the 68k monitor's image-load path does not exist yet. The
parts kept here are the ones that are about the tty rather than about any
particular firmware.

No pyserial: termios configures the tty directly, so this runs on a bare Debian
box with nothing installed.
"""

import os
import sys
import termios
import time

BAUD = termios.B115200


def open_raw(path):
    """8N1, no flow control, no echo, fully non-blocking reads."""
    fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    a = termios.tcgetattr(fd)
    a[0] = 0                                              # iflag: no translation, no IXON
    a[1] = 0                                              # oflag: no post-processing
    a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL   # 8 data bits, no modem control
    a[3] = 0                                              # lflag: raw, no echo
    a[4] = a[5] = BAUD
    a[6] = list(a[6])
    a[6][termios.VMIN] = 0
    a[6][termios.VTIME] = 0
    termios.tcsetattr(fd, termios.TCSANOW, a)
    termios.tcflush(fd, termios.TCIOFLUSH)
    return fd


def read_available(fd):
    try:
        return os.read(fd, 4096)
    except BlockingIOError:
        return b""


def send_command(fd, text, timeout=3.0, char_delay=0.003):
    """Send one CR-terminated monitor command and read back to the next prompt.
    The monitor echoes what it receives, so the returned transcript shows both
    sides -- which is the point when the thing being tested is whether the RX
    path works at all.

    Characters are paced rather than written as one burst, and that is not
    politeness: the monitor echoes each received character, a blocking write on
    a UART with no FIFO costs a full character time (87us at 115200), and the
    next character arrives 87us later. At line rate every character is a
    coin flip, observed as a command losing its tail and merging with the next
    one. The monitor's input path is built for a person typing, so the host
    types. The loader's path is different and deliberately so: it does not echo,
    which is why send_image can push 4096 bytes at full rate without loss."""
    for ch in text.encode("latin-1") + b"\r":
        os.write(fd, bytes([ch]))
        termios.tcdrain(fd)
        time.sleep(char_delay)
    deadline = time.monotonic() + timeout
    out = bytearray()
    while time.monotonic() < deadline:
        chunk = read_available(fd)
        if chunk:
            out += chunk
            if out.endswith(b"> "):   # back at the prompt: command complete
                break
        else:
            time.sleep(0.002)
    return out.decode("latin-1")


def relay(fd, seconds):
    """Print whatever the board says after handover, decoded loosely -- a banner
    is text but a crashed CPU can emit anything."""
    deadline = time.monotonic() + seconds
    out = bytearray()
    while time.monotonic() < deadline:
        chunk = read_available(fd)
        if chunk:
            out += chunk
            sys.stdout.write(chunk.decode("latin-1"))
            sys.stdout.flush()
        else:
            time.sleep(0.005)
    return bytes(out)

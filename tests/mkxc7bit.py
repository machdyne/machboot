#!/usr/bin/env python3
"""
A synthetic Artix-7 bitstream shaped as openXC7's xc7frames2bit writes
one for an XC7A35T: the .bit header, the same packets before and after
the frames, and one FDRI write of every frame of the device (with the
two pad frames each row ends with) from frame address 0. Which frames
have content, and what, comes from a seed.

Used by tests/run_host.py for the MX modules (docs/mx.md): the firmware's
compressor (fw/xc7c.c) and tools/xc7compress.py must agree on it byte for
byte, and an install must leave exactly that in the slot.

  mkxc7bit.py OUT.bit SEED [PERCENT_WITH_CONTENT]
"""
import random, struct, sys

WPF = 101
GROUP_FRAMES = [1532, 1320, 1532, 384, 256, 384]	# fw/xc7_a35t.h, per row
IDCODE = 0x0362D093

def t1w(reg, n):
    return (1 << 29) | (2 << 27) | (reg << 13) | n

NOOP = 0x20000000

def make(seed, percent=40):
    r = random.Random(seed)
    w = []
    w += [0xFFFFFFFF] * 8 + [0x000000BB, 0x11220044, 0xFFFFFFFF, 0xFFFFFFFF, 0xAA995566]
    w += [NOOP, t1w(17, 1), 0, t1w(16, 1), 0, t1w(4, 1), 0, NOOP, t1w(4, 1), 7, NOOP, NOOP,
          t1w(19, 1), 0, t1w(9, 1), 0x02003FE5, t1w(14, 1), 0, t1w(12, 1), IDCODE, t1w(4, 1), 9, NOOP,
          t1w(6, 1), 0x401, t1w(5, 1), 0x501, t1w(6, 1), 0, t1w(24, 1), 0] + [NOOP] * 8
    w += [t1w(1, 1), 0, t1w(4, 1), 1, NOOP, t1w(2, 0)]
    nframes = sum(GROUP_FRAMES) + 2 * len(GROUP_FRAMES)
    w.append((2 << 29) | (2 << 27) | (nframes * WPF))
    for g in GROUP_FRAMES:
        for _ in range(g):
            if r.randrange(100) < percent:
                f = [0] * WPF
                for _ in range(r.randrange(1, 12)):
                    f[r.randrange(WPF)] = r.getrandbits(32) or 1
                w += f
            else:
                w += [0] * WPF
        w += [0] * (2 * WPF)
    w += [t1w(4, 1), 7, NOOP, NOOP, t1w(4, 1), 0x0A, NOOP, t1w(4, 1), 3] + [NOOP] * 100
    w += [t1w(4, 1), 5, NOOP, t1w(1, 1), 0x03BE0000, t1w(6, 1), 0x501, t1w(5, 1), 0x501,
          t1w(4, 1), 7, NOOP, NOOP, t1w(4, 1), 0x0D] + [NOOP] * 54
    cfg = struct.pack('>%dI' % len(w), *w)
    def field(k, s):
        s = s.encode() + b'\0'
        return k + struct.pack('>H', len(s)) + s
    head = struct.pack('>H', 9) + bytes([0x0F, 0xF0, 0x0F, 0xF0, 0x0F, 0xF0, 0x0F, 0xF0, 0x00]) + struct.pack('>H', 1)
    head += field(b'a', 'test;UserID=0XFFFFFFFF') + field(b'b', 'xc7a35tftg256-1')
    head += field(b'c', '2026/11/30') + field(b'd', '12:00:00')
    return head + b'e' + struct.pack('>I', len(cfg)) + cfg

if __name__ == '__main__':
    out, seed = sys.argv[1], int(sys.argv[2])
    pct = int(sys.argv[3]) if len(sys.argv) > 3 else 40
    open(out, 'wb').write(make(seed, pct))

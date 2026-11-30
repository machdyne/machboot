#!/usr/bin/env python3
# machboot: the MX test bitstream's fill (tests/mx/mxtest.v, FILL=1):
# 16384 pseudo-random words for $readmemh, and their CRC-32 (the
# firmware's, over the words as little-endian bytes) on stdout.
import struct, sys, zlib
out = sys.argv[1]
x = 0x2545F491
words = []
for _ in range(16384):
    x ^= (x << 13) & 0xFFFFFFFF
    x ^= x >> 17
    x ^= (x << 5) & 0xFFFFFFFF
    words.append(x)
with open(out, 'w') as f:
    for w in words:
        f.write('%08x\n' % w)
print('0x%08x' % zlib.crc32(struct.pack('<%dI' % len(words), *words)))

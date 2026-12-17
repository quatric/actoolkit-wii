#!/usr/bin/env python3
"""Builds data/models.bin.z from the game's Npc/Normal/Setup/<id>.bin files: 466 slots of 6180 bytes for ids 0..465
(a missing id is left zero), zlib-compressed after a 4-byte big-endian raw size. Usage: gen_models.py <Setup folder>"""

import os, struct, sys, zlib

src = sys.argv[1]
out = bytearray(466 * 6180)
n = 0
for i in range(466):
    p = os.path.join(src, "%d.bin" % i)
    if os.path.exists(p):
        d = open(p, "rb").read()
        assert len(d) == 6180, p
        out[i * 6180 : (i + 1) * 6180] = d
        n += 1
dst = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data", "models.bin.z")
open(dst, "wb").write(struct.pack(">I", len(out)) + zlib.compress(bytes(out), 9))
print(n, "models")

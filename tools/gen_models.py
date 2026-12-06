#!/usr/bin/env python3
"""Builds data/models.bin from the game's Npc/Normal/Setup/<id>.bin files: 256 slots of 6180 bytes for ids 210..465
(a missing villager is left zero). Usage: gen_models.py <Setup folder>"""
import os, sys
src = sys.argv[1]
out = bytearray(256 * 6180)
n = 0
for i in range(256):
    p = os.path.join(src, "%d.bin" % (210 + i))
    if os.path.exists(p):
        d = open(p, "rb").read()
        assert len(d) == 6180, p
        out[i * 6180:(i + 1) * 6180] = d
        n += 1
open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data", "models.bin"), "wb").write(out)
print(n, "models")

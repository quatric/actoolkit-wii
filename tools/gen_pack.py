#!/usr/bin/env python3
"""Builds data/pack.bin.z from tools/pack.bin (the game's Npc/Normal/Setup/pack.bin, 454 villagers): zlib-compressed
after a 4-byte big-endian raw size."""

import os, struct, zlib

here = os.path.dirname(os.path.abspath(__file__))
d = open(os.path.join(here, "pack.bin"), "rb").read()
open(os.path.join(here, "..", "data", "pack.bin.z"), "wb").write(struct.pack(">I", len(d)) + zlib.compress(d, 9))

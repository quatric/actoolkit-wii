#!/usr/bin/env python3
"""Rewrites the Deluxe villager models (ids 210-465) in data/models.bin.z in the layout of the game's own ones.

A model is an LZ10-compressed BRRES with one PLT0 ("skin") and the TEX0 textures, then a CRC32 at 0x1820. The Deluxe
ones were built by another tool: section version 1 instead of 3, the Textures group before Palettes, and the palette
stored after the textures. Each is rebuilt on a vanilla model with the same textures (names, sizes, formats): the
vanilla file is kept and every section's contents from 0x18 on (format fields and data) come from the Deluxe model.
Already converted models are left alone, so running it twice changes nothing. Usage: fix_deluxe_models.py"""

import os, struct, sys, zlib

SLOT, LIMIT, SEED = 6180, 0x1820, 0x04201018


def u16(b, o):
    return struct.unpack_from(">H", b, o)[0]


def u32(b, o):
    return struct.unpack_from(">I", b, o)[0]


def s32(b, o):
    return struct.unpack_from(">i", b, o)[0]


def lz10_dec(d):
    if d[0] != 0x10:
        raise ValueError("not LZ10")
    n, o, i = d[1] | d[2] << 8 | d[3] << 16, bytearray(), 4
    while len(o) < n:
        f = d[i]
        i += 1
        for b in range(8):
            if len(o) >= n:
                break
            if f & (0x80 >> b):
                x = d[i] << 8 | d[i + 1]
                i += 2
                for _ in range((x >> 12) + 3):
                    o.append(o[-((x & 0xFFF) + 1)])
            else:
                o.append(d[i])
                i += 1
    return bytes(o)


def lz10_enc(d):
    """Greedy LZ10 with a hash chain; the result always decodes back to d (checked by the caller)."""
    out, i, n, heads = bytearray([0x10, len(d) & 0xFF, len(d) >> 8 & 0xFF, len(d) >> 16 & 0xFF]), 0, len(d), {}
    while i < n:
        flag_at = len(out)
        out.append(0)
        flags = 0
        for b in range(8):
            if i >= n:
                break
            best, bpos = 0, 0
            if i + 3 <= n:
                for p in reversed(heads.get(d[i : i + 3], [])[-64:]):
                    if i - p > 0x1000:
                        break
                    l = 3
                    while l < 18 and i + l < n and d[p + l] == d[i + l]:
                        l += 1
                    if l > best:
                        best, bpos = l, p
                    if l == 18:
                        break
            take = best if best >= 3 else 1
            if best >= 3:
                disp = i - bpos - 1
                out += bytes([(best - 3) << 4 | disp >> 8, disp & 0xFF])
                flags |= 0x80 >> b
            else:
                out.append(d[i])
            for k in range(i, i + take):
                if k + 3 <= n:
                    heads.setdefault(d[k : k + 3], []).append(k)
            i += take
        out[flag_at] = flags
    return bytes(out)


def name_at(b, o):
    return b[o : b.index(0, o)].decode()


def dict_entries(b, base):
    out = []
    for k in range(1, u32(b, base + 4) + 1):
        e = base + 8 + k * 16
        out.append((name_at(b, base + s32(b, e + 8)), base + s32(b, e + 12)))
    return out


def groups(d):
    return dict_entries(d, u16(d, 12) + 8)


def sections(d):
    return {(g, n): (o, u32(d, o + 4)) for g, go in groups(d) for n, o in dict_entries(d, go)}


def signature(d):
    return len(d), tuple(
        sorted(
            (k, v[1], d[v[0] + 0x18 : v[0] + 0x28] if k[0].startswith("Textures") else b"")
            for k, v in sections(d).items()
        )
    )


_table = []
for _i in range(256):
    _c = _i
    for _ in range(8):
        _c = (_c >> 1) ^ 0xEDB88320 if _c & 1 else _c >> 1
    _table.append(_c)


def crc(b, seed=SEED):
    r = seed
    for x in b:
        r = (r >> 8) ^ _table[(r ^ x) & 0xFF]
    return ~r & 0xFFFFFFFF


def convert(dlx, tmpl):
    out, src, dst = bytearray(tmpl), sections(dlx), sections(tmpl)
    for k, (o, ln) in dst.items():
        so, sl = src[k]
        assert sl == ln, k
        out[o + 0x18 : o + ln] = dlx[so + 0x18 : so + ln]
    return bytes(out)


def main():
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data", "models.bin.z")
    raw = open(path, "rb").read()
    blob = bytearray(zlib.decompress(raw[4:]))
    assert len(blob) == u32(raw, 0) == 466 * SLOT
    slot = lambda i: blob[i * SLOT : (i + 1) * SLOT]
    vanilla = {}
    for i in range(210):
        if slot(i)[5:9] == b"bres":
            d = lz10_dec(slot(i))
            vanilla.setdefault(signature(d), d)
    done = skipped = 0
    for i in range(210, 466):
        s = slot(i)
        if s[5:9] != b"bres":
            continue
        d = lz10_dec(s)
        if groups(d)[0][0].startswith("Palettes"):
            skipped += 1
            continue
        t = vanilla.get(signature(d))
        if t is None:
            sys.exit("no vanilla model has the textures of %d" % i)
        new = convert(d, t)
        z = lz10_enc(new)
        assert lz10_dec(z) == new and len(z) <= LIMIT, i
        block = z + bytes(LIMIT - len(z))
        blob[i * SLOT : (i + 1) * SLOT] = block + struct.pack(">I", crc(block))
        done += 1
    if done:
        open(path, "wb").write(struct.pack(">I", len(blob)) + zlib.compress(bytes(blob), 9))
    print(done, "converted,", skipped, "already in the vanilla layout")


if __name__ == "__main__":
    main()

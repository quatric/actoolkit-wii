/*
 * ACToolkit for Wii - patches the running IOS in MEM2 (needs HW_AHBPROT off).
 * Copyright (C) 2026 quatric. GPL-3.0-or-later, see LICENSE.
 *
 * Each patch is a run of bytes found in IOS's code and the bytes written over
 * part of it; the patterns are the well-known ones the Wii homebrew scene has
 * used since 2010, taken here from GodModeWii's iospatch.c. The ISFS patch
 * turns the permission check in the FS module into an unconditional pass, so
 * the app can open another title's save folder (the City Folk save) instead of
 * getting -102 (ISFS_EACCES).
 */
#include <string.h>
#include <ogc/cache.h>
#include <ogc/machine/processor.h>

#include "iospatch.h"

typedef struct {
    const u8 *find; u8 find_len;
    u8 at;                       /* where the new bytes go, from the start of the match */
    const u8 *put; u8 put_len;
} patch_t;

#define P(f, a, p) { f, sizeof(f), a, p, sizeof(p) }

static const u8 ahbprot_f[] = { 0x68, 0x5B, 0x22, 0xEC, 0x00, 0x52, 0x18, 0x9B, 0x68, 0x1B, 0x46, 0x98, 0x07, 0xDB };
static const u8 ahbprot_p[] = { 0x01 };
static const u8 isfs_f[]    = { 0x42, 0x8B, 0xD0, 0x01, 0x25, 0x66 };
static const u8 bal_p[]     = { 0xE0 };   /* Thumb: a conditional branch becomes always */

/* Patch every match of each pattern; returns the number patched, or -1 without access. */
static int apply(const patch_t *ps, int n)
{
    if (!AHBPROT_DISABLED) return -1;
    write32(0x0D8B420A, read32(0x0D8B420A) & 0xFFFF);   /* MEM2 protection off */
    u8 *lo = (u8 *)*(vu32 *)0x80003134;                  /* where IOS starts in MEM2 */
    u8 *hi = (u8 *)0x94000000;
    int count = 0;
    for (int k = 0; k < n; k++) {
        const patch_t *p = &ps[k];
        for (u8 *m = lo; m + p->find_len <= hi; m++) {
            if (*m != p->find[0] || memcmp(m, p->find, p->find_len)) continue;
            memcpy(m + p->at, p->put, p->put_len);
            DCFlushRange((void *)((u32)(m + p->at) & ~31), 64);
            ICInvalidateRange((void *)((u32)(m + p->at) & ~31), 64);
            count++;
        }
    }
    return count;
}

int iospatch_ahbprot(void)
{
    static const patch_t ps[] = { P(ahbprot_f, 25, ahbprot_p) };
    return apply(ps, 1);
}

int iospatch_isfs(void)
{
    static const patch_t ps[] = { P(isfs_f, 2, bal_p) };
    return apply(ps, 1);
}

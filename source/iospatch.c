/* Runtime IOS patch: lets the app open other titles' files (the City Folk save) through ISFS.
 * Needs AHBPROT cleared, which the Homebrew Channel does for an app whose meta.xml has <ahb_access/>
 * (or a cIOS / Aeplet-style loader). Without it ISFS_Open on /title/00010000/... returns -102 (ISFS_EACCES). */
#include <gccore.h>
#include <string.h>
#include "iospatch.h"

#define HW_AHBPROT   0xCD800064
#define MEM_PROT     0xCD8B420A
#define IOS_MEM_LO   0x93400000
#define IOS_MEM_HI   0x94000000

static const u8 ISFS_OLD[] = { 0x42, 0x8B, 0xD0, 0x01, 0x25, 0x66 };
static const u8 ISFS_NEW[] = { 0x42, 0x8B, 0xE0, 0x01, 0x25, 0x66 };

bool iospatch_ahbprot_off(void)
{
    return *(volatile u32 *)HW_AHBPROT == 0xFFFFFFFF;
}

int iospatch_isfs(void)
{
    if (!iospatch_ahbprot_off()) return -1;
    *(volatile u16 *)MEM_PROT = 0;                 /* lift the IOS memory protection */
    int n = 0;
    for (u8 *p = (u8 *)IOS_MEM_LO; p < (u8 *)IOS_MEM_HI - sizeof ISFS_OLD; p++) {
        if (memcmp(p, ISFS_OLD, sizeof ISFS_OLD)) continue;
        memcpy(p, ISFS_NEW, sizeof ISFS_NEW);
        DCFlushRange(p, sizeof ISFS_NEW);
        ICInvalidateRange(p, sizeof ISFS_NEW);
        n++;
    }
    return n;
}

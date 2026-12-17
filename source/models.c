#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "editors.h"

extern const uint8_t ac_models_z[], ac_models_z_end[], ac_pack_z[], ac_pack_z_end[], ac_designs_z[], ac_designs_z_end[],
    ac_dlc_z[], ac_dlc_z_end[]; /* modeldata.S */

/* A bundled file, inflated on first use (NULL when out of memory or the stream is bad). */
static const uint8_t *inflate_bundle(const uint8_t *z, const uint8_t *end, size_t *len)
{
    uLongf n = (uLongf)z[0] << 24 | z[1] << 16 | z[2] << 8 | z[3];
    uint8_t *b = malloc(n);
    if (!b) return NULL;
    if (uncompress(b, &n, z + 4, end - z - 4) != Z_OK) {
        free(b);
        return NULL;
    }
    *len = n;
    return b;
}

const uint8_t *bundled_pack(size_t *len)
{
    static const uint8_t *p;
    static size_t n;
    if (!p) p = inflate_bundle(ac_pack_z, ac_pack_z_end, &n);
    *len = n;
    return p;
}

/* Official design i's 0x880-byte City Folk pattern record, or NULL. */
const uint8_t *official_design(int i)
{
    static const uint8_t *d;
    static size_t n;
    if (!d) d = inflate_bundle(ac_designs_z, ac_designs_z_end, &n);
    if (!d || i < 0 || (size_t)(i + 1) * 0x880 > n) return NULL;
    return d + (size_t)i * 0x880;
}

/* Official DLC item i's 0x2000-byte BITM, or NULL. */
const uint8_t *official_dlc_item(int i)
{
    static const uint8_t *d;
    static size_t n;
    if (!d) d = inflate_bundle(ac_dlc_z, ac_dlc_z_end, &n);
    if (!d || i < 0 || (size_t)(i + 1) * 0x2000 > n) return NULL;
    return d + (size_t)i * 0x2000;
}

/* The model block (LZ10-packed BRRES) of villager id 0..465, or NULL when there is none. */
const uint8_t *villager_model(int id)
{
    static const uint8_t *m;
    static size_t n;
    if (!m) m = inflate_bundle(ac_models_z, ac_models_z_end, &n);
    if (!m || id < 0 || (size_t)(id + 1) * 6180 > n) return NULL;
    const uint8_t *b = m + (size_t)id * 6180;
    return memcmp(b + 5, "bres", 4) ? NULL : b;
}

#include <string.h>

#include "editors.h"

extern const unsigned char ac_models_bin[];   /* modeldata.S: 466 slots of 6180 bytes, ids 0..465 */

/* The model block (LZ10-packed BRRES) of villager id, or NULL when there is none. */
const uint8_t *villager_model(int id)
{
    if (id < 0 || id > 465) return NULL;
    const uint8_t *m = ac_models_bin + (size_t)id * 6180;
    return memcmp(m + 5, "bres", 4) ? NULL : m;
}

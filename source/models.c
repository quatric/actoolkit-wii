#include <string.h>

#include "editors.h"

extern const unsigned char ac_models_bin[];   /* modeldata.S: 256 slots of 6180 bytes, ids 210..465 */

/* The model block of a Deluxe villager (id 210..465), or NULL when the game only has it on its disc. */
const uint8_t *villager_model(int id)
{
    if (id < 210 || id > 465) return NULL;
    const uint8_t *m = ac_models_bin + (size_t)(id - 210) * 6180;
    return memcmp(m + 5, "bres", 4) ? NULL : m;
}

/* The City Folk DLC the game itself downloads over WiiConnect24, fetched from the RiiConnect24 server
 * (nwcs.wii.rc24.xyz): an AES-128-OFB encrypted WC24 file holding a U8 archive with the week's items as BITM files. */
#ifndef DLCNET_H
#define DLCNET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DLCNET_MAX_ITEMS 4
#define DLCNET_BITM_SIZE 0x2000

typedef struct {
    char name[16];                          /* the file in the archive: "item.bin", "design.bin" */
    uint8_t bitm[DLCNET_BITM_SIZE];
} dlcnet_item_t;

typedef struct {
    dlcnet_item_t items[DLCNET_MAX_ITEMS];
    int count;
    uint8_t *raw;      /* the whole decrypted U8 archive, what the game keeps as game_data.bin (malloc'd) */
    size_t raw_len;
} dlcnet_set_t;

/* Frees the set's raw archive (the set must have been zeroed once before first use). */
void dlcnet_free(dlcnet_set_t *s);

/* The file the game reads its DLC from, in the root of the title's wc24dl.vff */
#define DLCNET_VFF_FILE "game_data.bin"

/* "US", "Europe", ...: region r is 0..DLCNET_REGIONS-1 */
#define DLCNET_REGIONS 4
extern const char *const dlcnet_region_names[DLCNET_REGIONS];

/* Download and unpack the DLC for a region. Brings the network up, draws its own progress screen (B cancels).
 * Returns true with *out filled; else false and err says why. */
bool dlcnet_fetch(int region, dlcnet_set_t *out, const char **err);

/* The decrypt and unpack half, on a downloaded file (also the unit-testable part). */
bool dlcnet_unpack(const uint8_t *file, size_t len, dlcnet_set_t *out, const char **err);

#endif

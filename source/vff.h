/* Wii VFF volumes (wc24dl.vff, the downloads WiiConnect24 keeps in a game's save folder): a 32-byte header, two FAT
 * copies, a 4096-byte root directory, then the data clusters. This writes one file into the root of a VFF held in
 * memory, with a long file name the way the Wii's own VF library stores it. */
#ifndef VFF_H
#define VFF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Puts `data` into the VFF's root directory as `name`, replacing a file of that name. The volume keeps its size.
 * False with *err set when the volume isn't a VFF, is full, or has no free directory slot. */
bool vff_put(uint8_t *vff, size_t len, const char *name, const uint8_t *data, size_t n, const char **err);

/* The file `name` in the root (case-insensitive): a pointer into the volume copied out to a malloc'd buffer (free
 * it), its size in *n; NULL if there's no such file or the volume is bad. */
uint8_t *vff_get(const uint8_t *vff, size_t len, const char *name, size_t *n);

#endif

#ifndef FILES_H
#define FILES_H
/* Where saves come from and go to: SD / USB (.dat .gci .gcs raw, data.bin), the Wii NAND, GameCube memory cards. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "save.h"

void files_init(void);
/* A file browser over every mounted drive. Returns false on cancel. */
bool browse_file(const char *title, char *out, size_t n);
bool browse_file_at(const char *title, const char *start, char *out,
                    size_t n);                      /* start: a folder like "sd:/ACToolkit/" */
uint8_t *read_whole(const char *path, size_t *len); /* malloc'd */
bool write_whole(const char *path, const uint8_t *buf, size_t len);
bool sd_dir(char *out, size_t n); /* "sd:/ACToolkit" (made), or usb */

/* Wii saves on the NAND: ACCF's RVFOREST.DAT under /title/00010000/<RUUE|RUUP|RUUJ|RUUK>/data. */
#define NAND_PREFIX "nand:"
extern char nand_diag[240];            /* why nand_find_accf found nothing */
extern bool nand_full;                 /* the ISFS permission check was patched (cross-title saves open) */
int nand_find_accf(char paths[4][64]); /* how many ACCF saves are installed */
uint8_t *nand_read(const char *path, size_t *len, int *err);
bool nand_write(const char *path, const uint8_t *buf, size_t len, int *err);

/* A Wii save backup (data.bin): the save file inside it, decrypted. */
uint8_t *databin_extract(const char *path, size_t *len, char *err, size_t errn);
bool databin_is(const char *path);

/* Opens whatever `path` names (a NAND path, data.bin, or a plain save) into s. */
bool load_any(ac_save_t *s, const char *path, char *err, size_t errn);
#endif

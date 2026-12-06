#ifndef MCARD_H
#define MCARD_H
/* GameCube memory cards in the Wii's Memory Card slots (original Wii only): the Animal Crossing saves on a card
 * are read as standard .gci images and written back in place. Adapted from GodModeWii's mcard.c. */
#include <gccore.h>
#include <ogc/card.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    char name[48];
    char game[5];
    u32 len;            /* bytes of save data (no .gci header) */
    card_dir dir;
} mc_save_t;

#define MC_MAX 64
/* Mounts the card in slot chn (0 = A, 1 = B) and lists its Animal Crossing saves. >= 0: how many; < 0: error,
 * with the reason in note. */
int mc_scan(int chn, mc_save_t *out, int max, char *note, size_t note_n);
/* The save as a .gci image (0x40 byte header + data), malloc'd. */
u8 *mc_read_gci(int chn, const mc_save_t *sv, size_t *len);
/* Writes the data part of a .gci image over the save on the card (same size only). */
bool mc_write_gci(int chn, const mc_save_t *sv, const u8 *gci, size_t len, const char **err);
void mc_shutdown(void);
#endif

#ifndef ITEMS_H
#define ITEMS_H
#include "save.h"
/* Item and villager names, and the item picker. */
const char *ac_item_name(const ac_save_t *s, int code, char *tmp, size_t n);
int ac_item_category(const ac_save_t *s, int code); /* ACCF category index, or -1 */
int ac_dlc_orphans(const ac_save_t *s, char *out,
                   size_t n); /* DLC items with no DLC slot (crash the game); report into out */
/* The picker: category (+/-), name search (1), raw code (2). False on cancel. */
bool pick_item(const ac_save_t *s, const char *title, int cur, int *out);
const char *ac_npc_name(const ac_save_t *s, int id, char *tmp, size_t n);
/* All the villagers the loaded game knows: id and name, for the picker. */
bool pick_npc(const ac_save_t *s, int cur, int *out);
#endif

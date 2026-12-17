#ifndef EDITORS_H
#define EDITORS_H
#include "save.h"

/* Each editor works on the loaded save in memory. */
void ed_player(ac_save_t *s);
void ed_town(ac_save_t *s);
void ed_storage(ac_save_t *s);
void ed_houses(ac_save_t *s);
const uint8_t *villager_model(int id);            /* models.c */
const uint8_t *bundled_pack(size_t *len);         /* models.c: the built-in pack.bin */
const uint8_t *official_design(int i);            /* models.c: official_designs[i]'s pattern record */
const uint8_t *official_dlc_item(int i);          /* models.c: official_dlc_items[i]'s BITM */
bool pack_ask(const uint8_t **pack, size_t *len); /* main.c: the NPC pack.bin, found or picked */
void ed_villagers(ac_save_t *s, const uint8_t *pack, size_t packlen);
void ed_stalk(ac_save_t *s);
void ed_collections(ac_save_t *s);
void ed_dlc(ac_save_t *s);
void ed_tools(ac_save_t *s, const uint8_t *orig, size_t origlen); /* orig: the save as opened, or NULL */
#endif

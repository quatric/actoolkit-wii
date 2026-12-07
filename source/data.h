#ifndef DATA_H
#define DATA_H
#include <stdint.h>

/* Item and villager name tables, generated from the ACToolkit (Linux) databases by tools/gen_data.py. */

typedef struct { uint16_t code; uint8_t cat; const char *name; } item_name_t;
typedef struct { uint16_t code; const char *name; } gc_item_name_t;
typedef struct {
    uint16_t id; const char *name; uint8_t species, personality, birth_month, birth_day; const char *catchphrase;
} accf_npc_t;
typedef struct { uint16_t id; const char *name; } gc_npc_t;

typedef struct { int bit; const char *name; } ac_flag_name_t;   /* bit -1 ends a list */
extern const ac_flag_name_t AC_TOWN_FLAG_NAMES[];
extern const ac_flag_name_t AC_PLAYER_FLAG_NAMES[4][1 + 160];
extern const char *const accf_category_names[];
extern const int accf_category_count;
extern const item_name_t accf_items[];
extern const int accf_item_count;
extern const gc_item_name_t gc_items[];
extern const int gc_item_count;
extern const char *const species_names[];
extern const int species_count;
/* the official City Folk designs (data_designs.c, records in data/designs.bin.z, tools/gen_designs.py) */
typedef struct { const char *name, *language; } official_design_t;
extern const official_design_t official_designs[];
extern const int official_design_count;
/* the official City Folk DLC items (data_dlc_items.c, BITMs in data/dlc_items.bin.z, tools/gen_dlc_items.py):
 * slot is the DLC slot each goes to (BITM + 0x167, Nintendo's for the official ones), code its item code */
typedef struct { const char *name; int slot; uint16_t code; } official_dlc_item_t;
extern const official_dlc_item_t official_dlc_items[];
extern const int official_dlc_item_count;
extern const char *const personality_names[];
extern const int personality_count;
extern const accf_npc_t accf_vanilla_npcs[];
extern const int accf_vanilla_npc_count;
extern const accf_npc_t accf_deluxe_npcs[];
extern const int accf_deluxe_npc_count;
extern const gc_npc_t gc_villagers[];
extern const int gc_villager_count;
extern const gc_npc_t gc_special_npcs[];
extern const int gc_special_npc_count;
extern const char *const gc_chars[256];
extern const char *const eplus_chars[256];

extern const uint32_t gc_pattern_palettes[16][15];   /* ARGB, from ACSE */
extern const uint32_t cf_pattern_palettes[16][15];
#endif

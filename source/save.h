#ifndef SAVE_H
#define SAVE_H
/* The save handler: a port of save_handler.py and game_profiles.py from ACToolkit (Linux).
 * Every multi-byte value is big-endian, as in the files, and the save is edited in place in RAM.
 * Strings in and out are UTF-8; the games' own encodings are translated on the way. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { GT_GC_VANILLA, GT_GC_DELUXE, GT_GC_EPLUS, GT_WII_ACCF, GT_WII_ACCF_DELUXE } game_type_t;
typedef enum { CT_RAW, CT_GCI, CT_GCS, CT_GC_RAW } container_t;
typedef enum { ENC_UTF16_BE, ENC_GC, ENC_EPLUS } string_enc_t;

typedef struct {
    game_type_t game_type;
    const char *display_name;
    int save_payload_size;
    string_enc_t string_encoding;
    bool crc32;                 /* ACCF: CRC32 regions; else GC 16-bit sum */
    bool is_duplicated;
    int empty_item;
    int save_data_start;
    int checksum_offset;
    int player_start, player_stride, player_count;
    int p_name, p_name_max, p_town_name, p_wallet, p_bank, p_debt, p_pockets, p_pockets_count;
    int p_face, p_hair, p_hair_color, p_tan, p_hat, p_shirt, p_held_item, p_emotions, p_emotion_count, p_catalog;
    int town_name_offset, town_id_offset, donation_offset;
    int town_data_offset, town_data_size, town_grid_width, town_grid_height, town_item_count;
    int acre_data_offset, acre_count, acre_x_count, acre_y_count;
    int grass_data_offset, grass_data_size, grass_type_offset, buried_data_offset, buried_data_size;
    int nook_style_offset, nook_items_offset, nook_item_count, nook_item_stride;
    int gate_style_offset, building_base, building_count, sign_base, sign_count;
    int house_start, house_stride, house_count, room_count, room_stride;
    int room_start;             /* GC: the first room within a house, after its header */
    int villager_start, villager_stride, villager_count;
    int v_exists, v_id, v_personality, v_catchphrase, v_catchphrase_max, v_shirt;
    int v_carpet, v_wallpaper, v_umbrella, v_furniture, v_kk_song, v_id2;
    int stalk_base, stalk_buy_offset, stalk_sell_offset, stalk_sell_count, stalk_pattern_offset, stalk_pattern_max;
    int museum_base;
    bool has_museum;
    int pattern_base, pattern_stride, pattern_count, pat_pixels, pat_pixels_size, pat_palette;
    int pat_title, pat_title_size, pat_creator, pat_creator_size;
    int letter_base, letter_stride, letter_count;
    bool has_letters;
    int drawers_base, drawers_per_player_stride, drawers_count;
    bool drawers_is_global;
    int lost_found_offset, lost_found_count, recycle_offset, recycle_count;
    bool has_dlc;
    int island_offset, island_name_offset, island_name_max;
    bool has_island, has_emotions, has_catalog, has_points;
} ac_profile_t;

typedef struct {
    uint8_t *data;
    size_t len;
    bool modified;
    char path[256];
    game_type_t game_type;
    container_t container;
    ac_profile_t prof;
    int save_start;
} ac_save_t;

#define ACCF_SAVE_SIZE 0x40F340
#define ACCF_PLAYERS 4
#define DLC_SLOT_COUNT 256
#define DLC_SLOT_SIZE 0x2000

/* ---- lifecycle ---- */
void ac_init(ac_save_t *s);
void ac_free(ac_save_t *s);
/* Takes ownership of buf (malloc'd). False when the size / header isn't a known save. */
bool ac_load(ac_save_t *s, uint8_t *buf, size_t len, const char *path);
bool ac_open(ac_save_t *s, const char *path);
void ac_prepare(ac_save_t *s);                    /* checksums, and the second copy of a GC save */
bool ac_save(ac_save_t *s, const char *path);     /* path NULL: the file it came from */
bool ac_detect(const uint8_t *d, size_t n, game_type_t *gt, container_t *ct, int *start);
void ac_profile_for(game_type_t gt, ac_profile_t *out);

static inline bool ac_is_gc(const ac_save_t *s) { return s->game_type <= GT_GC_EPLUS; }
static inline bool ac_is_eplus(const ac_save_t *s) { return s->game_type == GT_GC_EPLUS; }
static inline bool ac_is_accf(const ac_save_t *s) { return s->game_type >= GT_WII_ACCF; }

/* ---- bytes (out of range: reads give 0, writes are ignored) ---- */
uint8_t ac_u8(const ac_save_t *s, size_t off);
uint16_t ac_u16(const ac_save_t *s, size_t off);
uint32_t ac_u32(const ac_save_t *s, size_t off);
void ac_w8(ac_save_t *s, size_t off, uint32_t v);
void ac_w16(ac_save_t *s, size_t off, uint32_t v);
void ac_w32(ac_save_t *s, size_t off, uint32_t v);
bool ac_in_range(const ac_save_t *s, size_t off, size_t n);
static inline size_t ac_soff(const ac_save_t *s, int rel) { return (size_t)(s->save_start + rel); }

/* ---- strings ---- */
void ac_read_gc_string(const ac_save_t *s, size_t off, int max, char *out, size_t outsz);
void ac_write_gc_string(ac_save_t *s, size_t off, const char *text, int max);
void ac_read_string(const ac_save_t *s, size_t off, int max, char *out, size_t outsz);
void ac_write_string(ac_save_t *s, size_t off, const char *text, int max);
void ac_read_utf16(const ac_save_t *s, size_t off, int bytes, char *out, size_t outsz);
void ac_write_utf16(ac_save_t *s, size_t off, const char *text, int max_chars, int bytes);
/* True when the loaded game can write `ch` (a codepoint) in its text encoding. */
bool ac_can_encode(const ac_save_t *s, uint32_t cp);

/* ---- checksums ---- */
void ac_update_all_crc(ac_save_t *s);
/* Writes a line per mismatch into out; returns how many. */
int ac_check_all_crc(ac_save_t *s, char *out, size_t outsz);
uint32_t ac_crc_a(ac_save_t *s, int player, bool write);
uint32_t ac_crc_b(ac_save_t *s, bool write);
uint32_t ac_crc_c(ac_save_t *s, bool write);
uint32_t ac_crc_d(ac_save_t *s, bool write);
uint32_t ac_crc_dlc(ac_save_t *s, bool write);

/* ---- player ---- */
size_t ac_player_offset(const ac_save_t *s, int p);
bool ac_player_exists(ac_save_t *s, int p);
uint32_t ac_get_wallet(const ac_save_t *s, int p);
void ac_set_wallet(ac_save_t *s, int p, uint32_t v);
uint32_t ac_get_bank(const ac_save_t *s, int p);
void ac_set_bank(ac_save_t *s, int p, uint32_t v);
uint32_t ac_get_debt(const ac_save_t *s, int p);
void ac_set_debt(ac_save_t *s, int p, uint32_t v);
uint32_t ac_get_points(const ac_save_t *s, int p);                 /* Nook (Bell) points on hand */
void ac_set_points(ac_save_t *s, int p, uint32_t v);
uint32_t ac_get_nook_points(const ac_save_t *s, int p, int kind);   /* 0 on hand, 1 lifetime, 2 best balance */
void ac_set_nook_points(ac_save_t *s, int p, int kind, uint32_t v);
uint32_t ac_get_hra_score(const ac_save_t *s, int p);               /* City Folk: the last Happy Room Academy rating */
void ac_set_hra_score(ac_save_t *s, int p, uint32_t v);
bool ac_get_player_birthday(const ac_save_t *s, int p, int *month, int *day);   /* City Folk */
void ac_set_player_birthday(ac_save_t *s, int p, int month, int day);
void ac_get_player_name(const ac_save_t *s, int p, char *out, size_t n);
void ac_get_town_name(const ac_save_t *s, int p, char *out, size_t n);
void ac_set_town_name(ac_save_t *s, const char *name, int p);
int ac_get_town_id(const ac_save_t *s, int p);
void ac_get_island_name(const ac_save_t *s, char *out, size_t n);
void ac_set_island_name(ac_save_t *s, const char *name);
/* ---- GameCube islands (from ACSE): Animal Crossing has one, e+ one a player ---- */
int ac_island_count(const ac_save_t *s);
void ac_get_island_name_at(const ac_save_t *s, int i, char *out, size_t n);
void ac_set_island_name_at(ac_save_t *s, int i, const char *name);
uint16_t ac_island_item(const ac_save_t *s, int i, int idx);   /* idx: acre * 256 + row * 16 + column */
void ac_set_island_item(ac_save_t *s, int i, int idx, uint32_t v);
bool ac_island_buried(const ac_save_t *s, int i, int x, int y);   /* x 0-31, y 0-15 */
void ac_toggle_island_buried(ac_save_t *s, int i, int x, int y);
int ac_get_island_acre(const ac_save_t *s, int i, int side);   /* AC: acre id; e+: 0-3 */
void ac_set_island_acre(ac_save_t *s, int i, int side, int v);
int ac_island_bought(const ac_save_t *s, int i);                /* e+: 0/1; -1 elsewhere */
void ac_set_island_bought(ac_save_t *s, int i, bool v);
int ac_get_island_cabana(const ac_save_t *s, int i, uint16_t *out);   /* 256 items */
void ac_set_island_cabana(ac_save_t *s, int i, const uint16_t *items, int n);
int ac_islander_slot(const ac_save_t *s, int i);                /* the villager slot of island i's islander */
int ac_get_special_byte(const ac_save_t *s, int p);
uint32_t ac_get_donation(const ac_save_t *s);
void ac_set_donation(ac_save_t *s, uint32_t v);
int ac_rename_count(void);            /* copies changed by the last ac_update_*_name */
int ac_rename_extra_from(void);       /* index of the first copy found by the name alone */
size_t ac_rename_offset(int i);       /* where (the first 16) */
int ac_update_town_name(ac_save_t *s, int p, const char *name);
int ac_update_player_name(ac_save_t *s, int p, const char *name);

/* appearance */
int ac_get_face(const ac_save_t *s, int p);
void ac_set_face(ac_save_t *s, int p, int v);
int ac_get_hair(const ac_save_t *s, int p);
void ac_set_hair(ac_save_t *s, int p, int v);
int ac_get_hair_color(const ac_save_t *s, int p);
void ac_set_hair_color(ac_save_t *s, int p, int v);
int ac_get_tan(const ac_save_t *s, int p);
void ac_set_tan(ac_save_t *s, int p, int v);
int ac_get_shoe_color(const ac_save_t *s, int p);
void ac_set_shoe_color(ac_save_t *s, int p, int v);
void ac_get_emotions(const ac_save_t *s, int p, int out[4]);
void ac_set_emotions(ac_save_t *s, int p, const int e[4]);

/* ---- town ---- */
int ac_get_nook_style(const ac_save_t *s);
void ac_set_nook_style(ac_save_t *s, int v);
/* from ACSE: the town's native fruit (all games), the GameCube weather and train station */
int ac_get_native_fruit(const ac_save_t *s);   /* 0-4: GC Apple Cherry Pear Peach Orange, ACCF Apple Orange Pear Peach Cherry */
void ac_set_native_fruit(ac_save_t *s, int v);
int ac_get_weather(const ac_save_t *s);        /* GC: 0-4 None Rain Snow Cherry blossoms Fall leaves; -1 elsewhere */
void ac_set_weather(ac_save_t *s, int v);
int ac_get_train_station(const ac_save_t *s);  /* GC: 0-14; -1 elsewhere */
void ac_set_train_station(ac_save_t *s, int v);
int ac_get_grass_style(const ac_save_t *s);
void ac_set_grass_style(ac_save_t *s, int v);
/* City Folk flags (bit n is byte n / 8, bit n % 8, as the game's isFlag() reads them): the 64 town flags, and
 * each player's four banks of 160, 128, 128 and 128 */
#define AC_TOWN_FLAGS 64
int ac_player_flag_count(int bank);
bool ac_get_town_flag(const ac_save_t *s, int n);
void ac_set_town_flag(ac_save_t *s, int n, bool on);
bool ac_get_player_flag(const ac_save_t *s, int p, int bank, int n);
void ac_set_player_flag(ac_save_t *s, int p, int bank, int n, bool on);
int ac_get_perfect_days(const ac_save_t *s);        /* City Folk: -1 = not perfect */
void ac_set_perfect_days(ac_save_t *s, int v);
void ac_reset_money_tree(ac_save_t *s);            /* City Folk: gives every player the money tree chance back */
int ac_money_tree_used(const ac_save_t *s, int p);
int64_t ac_get_clock_offset(const ac_save_t *s);   /* City Folk: the game clock's offset in seconds */
void ac_set_clock_offset(ac_save_t *s, int64_t secs);
int ac_get_visitor(const ac_save_t *s, int wday);  /* City Folk: dVisitor_e (0 unset .. 9 Saharah) for Sunday=0 .. Saturday=6 */
void ac_set_visitor(ac_save_t *s, int wday, int v);
int ac_get_bugoff_score(const ac_save_t *s);       /* City Folk: the Bug-Off leader's score */
void ac_set_bugoff_score(ac_save_t *s, int v);
int ac_get_fishing_size(const ac_save_t *s);       /* City Folk: the fishing tourney leader's size, tenths of an inch */
void ac_set_fishing_size(ac_save_t *s, int v);
int ac_get_public_works_days(const ac_save_t *s);   /* City Folk: days left in the vote, 255 = none */
void ac_set_public_works_days(ac_save_t *s, int v);
int ac_get_house_variant(const ac_save_t *s);       /* City Folk: look of the villagers' houses, 0-4 */
void ac_set_house_variant(ac_save_t *s, int v);
int ac_get_gate_style(const ac_save_t *s);
void ac_set_gate_style(ac_save_t *s, int v);
void ac_clear_sold_out_flags(ac_save_t *s);
/* The town map is stored acre after acre (16x16 tiles each, 5 acres a row) in every game; City Folk's grass map
 * is, within each acre, eight blocks of 8x4 tiles (mattgj's ACToolkit 1.3 reads it so; a real save's grass only
 * looks continuous that way). */
int ac_town_tile_index(int x, int y);
int ac_grass_index(int x, int y);
enum { TASK_REMOVE_ITEMS, TASK_REMOVE_TREES, TASK_REMOVE_FLOWERS, TASK_REMOVE_ROCKS, TASK_REMOVE_PATTERNS,
       TASK_REMOVE_WEEDS, TASK_REVIVE_FLOWERS, TASK_REPLENISH_FRUIT, TASK_COUNT };
int ac_town_task(ac_save_t *s, int task);   /* City Folk; returns how many tiles changed */
/* ACToolkit 1.3's "Town Layout" .bin: grass, building and sign coordinates, buried map, item map (20270 bytes) */
#define AC_TOWN_LAYOUT_SIZE (6400 + 70 + 200 + 800 + 12800)
bool ac_export_town_layout(const ac_save_t *s, uint8_t *out);
bool ac_import_town_layout(ac_save_t *s, const uint8_t *in);
uint16_t ac_town_item(const ac_save_t *s, int idx);
void ac_set_town_item(ac_save_t *s, int idx, uint32_t v);
uint16_t ac_acre(const ac_save_t *s, int idx);
void ac_set_acre(ac_save_t *s, int idx, uint32_t v);
int ac_get_grass(const ac_save_t *s, int idx);
void ac_set_grass(ac_save_t *s, int idx, int v);
#define AC_BUILDING_COUNT 35
#define AC_SIGN_COUNT 100
extern const char *const ac_building_names[AC_BUILDING_COUNT];
void ac_get_building(const ac_save_t *s, int id, int *x, int *y);
void ac_set_building(ac_save_t *s, int id, int x, int y);
void ac_get_sign(const ac_save_t *s, int id, int *x, int *y);
void ac_set_sign(ac_save_t *s, int id, int x, int y);
bool ac_is_buried(const ac_save_t *s, int col, int row, int acre);
void ac_toggle_buried(ac_save_t *s, int col, int row, int acre);

/* ---- inventory ---- 0xFFF1 (ACCF) or 0 (GC) is empty */
int ac_get_pockets(const ac_save_t *s, int p, uint16_t *out);
void ac_set_pockets(ac_save_t *s, int p, const uint16_t *items, int n);
int ac_get_drawers(const ac_save_t *s, int p, uint16_t *out);       /* 160 */
void ac_set_drawers(ac_save_t *s, int p, const uint16_t *items, int n);
int ac_get_lost_found(const ac_save_t *s, uint16_t *out);
void ac_set_lost_found(ac_save_t *s, const uint16_t *items, int n);
int ac_get_recycle_bin(const ac_save_t *s, uint16_t *out);          /* 12 */
void ac_set_recycle_bin(ac_save_t *s, const uint16_t *items, int n);
int ac_get_nook_items(const ac_save_t *s, uint16_t *out);
void ac_set_nook_items(ac_save_t *s, const uint16_t *items, int n);

/* ---- houses ---- */
int ac_house_room_size(const ac_save_t *s);                 /* items per room grid */
int ac_get_house_room(const ac_save_t *s, int house, int room, uint16_t *out);
void ac_set_house_room(ac_save_t *s, int house, int room, const uint16_t *items, int n);

/* ---- catalog ---- */
int ac_catalog_total(const ac_save_t *s, int p, int range_start, int range_end);
void ac_fill_catalog(ac_save_t *s, int p, int range_start, int range_end);
void ac_fill_gc_catalog(ac_save_t *s, int p);
void ac_fill_gc_music(ac_save_t *s, int p);
int ac_gc_catalog_total(const ac_save_t *s, int p);
typedef struct { const char *name; int start, end; } catalog_range_t;
extern const catalog_range_t ac_catalog_ranges[];
extern const int ac_catalog_range_count;

/* ---- villagers ---- */
int ac_villager_count(const ac_save_t *s);
bool ac_slot_occupied(const ac_save_t *s, int slot);
int ac_get_resident_id(const ac_save_t *s, int slot);       /* 0xFFFF: empty */
void ac_set_resident_id(ac_save_t *s, int slot, int npc_id);
bool ac_write_villager_template(ac_save_t *s, int slot, int npc_id, const uint8_t *pack_entry, size_t n);
/* A villager's own 6180-byte model block (what the game draws from) over the slot's. */
bool ac_write_villager_model(ac_save_t *s, int slot, const uint8_t *model);
int ac_get_villager_personality(const ac_save_t *s, int slot);
void ac_set_villager_personality(ac_save_t *s, int slot, int v);
void ac_get_villager_catchphrase(const ac_save_t *s, int slot, char *out, size_t n);
void ac_set_villager_catchphrase(ac_save_t *s, int slot, const char *text);
/* field: 0 shirt 1 umbrella 2 wallpaper 3 carpet 4 kk_song; -1 when this game has none */
/* City Folk, from dAnimal_c: what the villager carries (mHeldItem), whether they're moving out (the top bit of the
 * state byte, with 0x40 for moving in), and what they remember of a player: friendship, a signed byte, found by the
 * player's id in the villager's 16 memories (-1 when there's none) */
int ac_get_villager_held(const ac_save_t *s, int slot);
void ac_set_villager_held(ac_save_t *s, int slot, int v);
bool ac_get_villager_moving_out(const ac_save_t *s, int slot);
void ac_set_villager_moving_out(ac_save_t *s, int slot, bool on);
int ac_villager_memory_of(const ac_save_t *s, int slot, int player);
int ac_get_villager_friendship(const ac_save_t *s, int slot, int player, int *value);   /* the memory index or -1 */
void ac_set_villager_friendship(ac_save_t *s, int slot, int player, int value);
int ac_get_villager_item(const ac_save_t *s, int slot, int field);
void ac_set_villager_item(ac_save_t *s, int slot, int field, int v);
int ac_get_villager_furniture(const ac_save_t *s, int slot, uint16_t out[11]);
void ac_set_villager_furniture(ac_save_t *s, int slot, const uint16_t items[11]);
bool ac_supports_villager_room(const ac_save_t *s);
/* City Folk only: the three gift furniture slots, birthday, name (all languages that match), move-in state */
int ac_get_villager_gifts(const ac_save_t *s, int slot, uint16_t out[4]);
void ac_set_villager_gifts(ac_save_t *s, int slot, const uint16_t items[4]);
bool ac_get_villager_birthday(const ac_save_t *s, int slot, int *month, int *day);
void ac_set_villager_birthday(ac_save_t *s, int slot, int month, int day);
void ac_get_villager_name(const ac_save_t *s, int slot, char *out, size_t n);
void ac_set_villager_name(ac_save_t *s, int slot, const char *name);
int ac_get_villager_state(const ac_save_t *s, int slot);   /* -1: not stored */

/* ---- stalk market ---- */
uint32_t ac_get_turnip_buy(const ac_save_t *s);
void ac_set_turnip_buy(ac_save_t *s, uint32_t v);
int ac_get_turnip_sell(const ac_save_t *s, uint32_t *out);  /* stalk_sell_count prices */
void ac_set_turnip_sell(ac_save_t *s, const uint32_t *prices, int n);
int ac_get_turnip_pattern(const ac_save_t *s);
bool ac_set_turnip_pattern(ac_save_t *s, int v);

/* ---- museum (ACCF) ---- values are 0 none, 1-4 the donating player */
enum { MUSEUM_FOSSIL, MUSEUM_FISH, MUSEUM_INSECT, MUSEUM_ART, MUSEUM_KINDS };
int ac_museum_slots(int kind);
int ac_get_museum(const ac_save_t *s, int kind, uint8_t *out);
void ac_set_museum(ac_save_t *s, int kind, const uint8_t *vals, int n);
void ac_fill_museum(ac_save_t *s, int player);
void ac_clear_museum(ac_save_t *s);
int ac_get_encyclopedia_insects(const ac_save_t *s, int p, bool *out);  /* 64 */
int ac_get_encyclopedia_fish(const ac_save_t *s, int p, bool *out);     /* 68 */
void ac_fill_encyclopedia(ac_save_t *s, int p);

/* ---- patterns ----
 * A pattern is (set, slot). Sets 0-3 are the players' own patterns; City Folk adds 4: the villagers' (one each),
 * 5: the town's (Able Sisters), 6-9: each player's house storage (64). Layout as PattView 3 and ACSE use it. */
int ac_pattern_sets(const ac_save_t *s);
int ac_pattern_set_count(const ac_save_t *s, int set);
const char *ac_pattern_set_name(const ac_save_t *s, int set, char *tmp, size_t n);
size_t ac_pattern_block(const ac_save_t *s, int set, int slot, size_t *len);   /* offset and size of the whole record */
void ac_get_pattern_title(const ac_save_t *s, int p, int slot, char *out, size_t n);
void ac_set_pattern_title(ac_save_t *s, int p, int slot, const char *title);
void ac_get_pattern_creator(const ac_save_t *s, int p, int slot, char *out, size_t n);
void ac_set_pattern_creator(ac_save_t *s, int p, int slot, const char *name);   /* City Folk only */
void ac_get_pattern_town(const ac_save_t *s, int p, int slot, char *out, size_t n);
void ac_set_pattern_town(ac_save_t *s, int p, int slot, const char *name);      /* City Folk only */
int ac_get_pattern_palette_rgb(const ac_save_t *s, int p, int slot, uint8_t rgb[16][3]);   /* 16 */
int ac_get_pattern_palette_index(const ac_save_t *s, int p, int slot);   /* 0-15 */
void ac_set_pattern_palette_index(ac_save_t *s, int p, int slot, int pal);
bool ac_get_pattern_pixels(const ac_save_t *s, int p, int slot, uint8_t px[32][32]);
bool ac_set_pattern_pixels(ac_save_t *s, int p, int slot, const uint8_t px[32][32]);

/* ---- letters (ACCF, read only) ---- */
int ac_get_letter_item(const ac_save_t *s, int p, int slot);
void ac_get_letter_header(const ac_save_t *s, int p, int slot, char *out, size_t n);
void ac_get_letter_body(const ac_save_t *s, int p, int slot, char *out, size_t n);
void ac_get_letter_sender(const ac_save_t *s, int p, int slot, char *out, size_t n);
bool ac_letter_empty(const ac_save_t *s, int p, int slot);
int ac_letter_count(const ac_save_t *s, int p);

/* ---- DLC (ACCF) ---- */
extern const char *const ac_dlc_langs[10];
bool ac_dlc_valid(const ac_save_t *s, int slot);
int ac_dlc_count(const ac_save_t *s);
int ac_dlc_base_id(const ac_save_t *s, int slot);
int ac_dlc_item_code(const ac_save_t *s, int slot);
int ac_dlc_slot_for_code(const ac_save_t *s, int code);   /* the DLC slot holding this item, or -1 */
int ac_give_dlc_to_pockets(ac_save_t *s, int p);          /* into empty pocket slots; returns how many */
uint32_t ac_dlc_price(const ac_save_t *s, int slot);
void ac_set_dlc_price(ac_save_t *s, int slot, uint32_t v);
void ac_dlc_name(const ac_save_t *s, int slot, int lang, char *out, size_t n);
void ac_set_dlc_name(ac_save_t *s, int slot, int lang, const char *name);
int ac_dlc_class_index(const ac_save_t *s, int slot);
int ac_dlc_drop_model(const ac_save_t *s, int slot);
void ac_clear_dlc_slot(ac_save_t *s, int slot);
bool ac_write_dlc_slot(ac_save_t *s, int slot, const uint8_t *bitm, size_t n);
bool ac_import_dlc(ac_save_t *s, int slot, const uint8_t *raw, size_t n);
bool ac_bitm_crc_ok(const uint8_t *raw, size_t n);   /* a full-size BITM's embedded checksum is valid (or there's none) */
int ac_find_empty_dlc_slot(const ac_save_t *s);
int ac_patch_catalog_for_dlc(ac_save_t *s, int p);
bool ac_clone_dlc_slot(ac_save_t *s, int src, int dst);
bool ac_create_dlc_entry(ac_save_t *s, int slot, const char *name, int base_id, uint32_t price, int class_idx,
                         int sub_id, int drop_model, int template_slot);

#endif

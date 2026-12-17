/* Game profiles and container detection: a port of game_profiles.py from ACToolkit (Linux). */
#include <string.h>

#include "save.h"

static const ac_profile_t GC_PROFILE = {
    .game_type = GT_GC_VANILLA,
    .display_name = "Animal Crossing (GameCube)",
    .save_payload_size = 0x26000,
    .string_encoding = ENC_GC,
    .crc32 = false,
    .is_duplicated = true,
    .empty_item = 0x0000,
    .checksum_offset = 0x12,
    .player_start = 0x20,
    .player_stride = 0x2440,
    .player_count = 4,
    .p_name = 0x00,
    .p_name_max = 8,
    .p_town_name = 0x08,
    .p_wallet = 0x8C,
    .p_bank = 0x122C,
    .p_debt = 0x90,
    .p_pockets = 0x68,
    .p_pockets_count = 15,
    .p_face = 0x15,
    .p_hair = 0x15,
    .p_hair_color = 0x15,
    .p_tan = 0x23C8,
    .p_hat = 0x00,
    .p_shirt = 0x108A,
    .p_held_item = 0x4A4,
    .p_emotions = 0x00,
    .p_emotion_count = 0,
    .p_catalog = 0x1108,
    .town_name_offset = 0x9120,
    .town_id_offset = 0x912A,
    .town_data_offset = 0x137A8,
    .town_data_size = 0x3C00,
    .town_grid_width = 16,
    .town_grid_height = 16,
    .town_item_count = 7680,
    .acre_data_offset = 0x173A8,
    .acre_count = 70,
    .acre_x_count = 7,
    .acre_y_count = 10,
    .grass_type_offset = 0x24184,
    .buried_data_offset = 0x20F1C,
    .buried_data_size = 0x3C0,
    .nook_style_offset = 0x20466,
    .nook_items_offset = 0x2040E,
    .nook_item_count = 39,
    .nook_item_stride = 2,
    /* rooms at +0x38 (ac-decomp mHm_hs_c and ACSE), the mailbox after them; not at the end of the house */
    .house_start = 0x9CE8,
    .house_stride = 0x26B0,
    .house_count = 4,
    .room_count = 3,
    .room_stride = 0x8A8,
    .room_start = 0x38,
    .villager_start = 0x17438,
    .villager_stride = 0x988,
    .villager_count = 16,
    .v_exists = 0x00,
    .v_id = 0x00,
    .v_personality = 0x0D,
    .v_catchphrase = 0x89D,
    .v_catchphrase_max = 10,
    .v_shirt = 0x8E4,
    .v_carpet = -1,
    .v_wallpaper = -1,
    .v_umbrella = -1,
    .v_furniture = -1,
    .v_kk_song = -1,
    .v_id2 = -1,
    .stalk_base = 0x20480,
    .stalk_buy_offset = 0x00,
    .stalk_sell_offset = 0x02,
    .stalk_sell_count = 6,
    .stalk_pattern_offset = 0x0E,
    .stalk_pattern_max = 2,
    .pattern_base = 0x1240,
    .pattern_stride = 0x220,
    .pattern_count = 8,
    .pat_pixels = 0x20,
    .pat_pixels_size = 0x200,
    .pat_palette = 0x10,
    .pat_title = 0x00,
    .pat_title_size = 16,
    .lost_found_offset = 0x20ED0,
    .lost_found_count = 20,
    .island_offset = 0x022540,
    .island_name_offset = 0x022540,
    .island_name_max = 8,
    .has_island = true,
    .has_catalog = true,
};

static const ac_profile_t EPLUS_PROFILE = {
    .game_type = GT_GC_EPLUS,
    .display_name = "Doubutsu no Mori e+ (GameCube)",
    .save_payload_size = 0x2E000,
    .string_encoding = ENC_EPLUS,
    .crc32 = false,
    .is_duplicated = true,
    .empty_item = 0x0000,
    .checksum_offset = 0x12,
    .player_start = 0x1C0,
    .player_stride = 0x26A0,
    .player_count = 4,
    .p_name = 0x00,
    .p_name_max = 6,
    .p_town_name = 0x06,
    .p_wallet = 0x94,
    .p_bank = 0x11B4,
    .p_debt = 0x98,
    .p_pockets = 0x64,
    .p_pockets_count = 15,
    .p_face = 0x11,
    .p_hair = 0x11,
    .p_hair_color = 0x11,
    .p_tan = 0x2348,
    .p_hat = 0x00,
    .p_shirt = 0xFF6,
    .p_held_item = 0x874,
    .p_emotions = 0x00,
    .p_emotion_count = 0,
    .p_catalog = 0x00,
    .town_name_offset = 0x14,
    .town_id_offset = 0x1C,
    .town_data_offset = 0x184C0,
    .town_data_size = 0x3C00,
    .town_grid_width = 16,
    .town_grid_height = 16,
    .town_item_count = 7680,
    .acre_data_offset = 0x1C0C0,
    .acre_count = 70,
    .acre_x_count = 7,
    .acre_y_count = 10,
    .grass_type_offset = 0x24484,
    .buried_data_offset = 0x22B1C,
    .buried_data_size = 0x3C0,
    /* the level is the top two bits of 0x223A8 (ACSE); 0x22302 is where the shop's items start */
    .nook_style_offset = 0x223A8,
    /* each house is 0x3860 with its rooms at +0x30 and that player's island at +0x2220 (ACSE) */
    .house_start = 0xA340,
    .house_stride = 0x3860,
    .house_count = 4,
    .room_count = 3,
    .room_stride = 0x8A8,
    .room_start = 0x30,
    .villager_start = 0x1C150,
    .villager_stride = 0x680,
    .villager_count = 19,
    .v_exists = 0x00,
    .v_id = 0x00,
    .v_personality = 0x0B,
    .v_catchphrase = 0x595,
    .v_catchphrase_max = 4,
    .v_shirt = 0x5DA,
    .v_carpet = -1,
    .v_wallpaper = -1,
    .v_umbrella = -1,
    .v_furniture = -1,
    .v_kk_song = -1,
    .v_id2 = -1,
    .stalk_base = 0x223C8,
    .stalk_buy_offset = 0x00,
    .stalk_sell_offset = 0x02,
    .stalk_sell_count = 6,
    .stalk_pattern_offset = 0x0E,
    .stalk_pattern_max = 2,
    .pattern_base = 0x11C0,
    .pattern_stride = 0x220,
    .pattern_count = 8,
    .pat_pixels = 0x20,
    .pat_pixels_size = 0x200,
    .pat_palette = 0x0A,
    .pat_title = 0x00,
    .pat_title_size = 10,
    .island_offset = 0x022540,
    .island_name_offset = 0x022540,
    .island_name_max = 6,
    .has_island = true,
};

static const ac_profile_t ACCF_PROFILE = {
    .game_type = GT_WII_ACCF,
    .display_name = "Animal Crossing: City Folk (Wii)",
    .save_payload_size = 0x40F340,
    .string_encoding = ENC_UTF16_BE,
    .crc32 = true,
    .is_duplicated = false,
    .empty_item = 0xFFF1,
    .player_start = 0,
    .player_stride = 0x86C0,
    .player_count = 4,
    .p_name = 0x7EFA,
    .p_name_max = 8,
    .p_town_name = 0x7EE4,
    .p_wallet = 0x1154,
    .p_bank = 0x115C,
    .p_debt = 0x1158,
    .p_pockets = 0x7F42,
    .p_pockets_count = 15,
    .p_face = 0x840A,
    .p_hair = 0x840B,
    .p_hair_color = 0x840C,
    .p_tan = 0x8416,
    .p_hat = 0x8418,
    .p_emotions = 0x8634,
    .p_emotion_count = 4,
    .p_catalog = 0x841A,
    .donation_offset = 0x5EC7C,
    .town_data_offset = 0x68476,
    .town_data_size = 0x3200,
    .town_grid_width = 80,
    .town_grid_height = 80,
    .town_item_count = 6400,
    .acre_data_offset = 0x68414,
    .acre_count = 49,
    .acre_x_count = 7,
    .acre_y_count = 7,
    .grass_data_offset = 0x6BCB6,
    .grass_data_size = 6400,
    .grass_type_offset = 0x6D5B7,
    .buried_data_offset = 0x6B676,
    .buried_data_size = 800,
    .nook_style_offset = 0x630C3,
    .nook_items_offset = 0x630C8,
    .nook_item_count = 36,
    .nook_item_stride = 4,
    .gate_style_offset = 0x5EAE0,
    .building_base = 0x5EB0A,
    .building_count = 35,
    .sign_base = 0x5EB92,
    .sign_count = 100,
    .house_start = 0x6DE6C,
    .house_stride = 0x15C0,
    .house_count = 4,
    .room_count = 6,
    .room_stride = 0x458,
    .villager_start = 0x21B20,
    .villager_stride = 0x3040,
    .villager_count = 10,
    .v_exists = 0x0000,
    .v_id = 0x1824,
    .v_personality = 0x230A,
    .v_catchphrase = 0x18EC,
    .v_catchphrase_max = 10,
    .v_shirt = 0x1826,
    .v_carpet = 0x1828,
    .v_wallpaper = 0x182A,
    .v_umbrella = 0x182C,
    .v_furniture = 0x182E,
    .v_kk_song = 0x1842,
    .v_id2 = 0x2308,
    .stalk_base = 0x63200,
    .stalk_buy_offset = 0x00,
    .stalk_sell_offset = 0x04,
    .stalk_sell_count = 14,
    .stalk_pattern_offset = 0x3C,
    .stalk_pattern_max = 3,
    .museum_base = 0x7352A,
    .has_museum = true,
    .pattern_base = 0x1160,
    .pattern_stride = 0x880,
    .pattern_count = 8,
    .pat_pixels = 0x000,
    .pat_pixels_size = 0x200,
    .pat_palette = 0x800,
    .pat_title = 0x84C,
    .pat_title_size = 32,
    .pat_creator = 0x838,
    .pat_creator_size = 16,
    .letter_base = 0x56E0,
    .letter_stride = 0x390,
    .letter_count = 10,
    .has_letters = true,
    .drawers_base = 0x1F3038,
    .drawers_per_player_stride = 0x140,
    .drawers_count = 160,
    .drawers_is_global = true,
    .lost_found_offset = 0x72DDA,
    .lost_found_count = 12,
    .recycle_offset = 0x72DF2,
    .recycle_count = 12,
    .has_dlc = true,
    .has_emotions = true,
    .has_catalog = true,
    .has_points = true,
};

void ac_profile_for(game_type_t gt, ac_profile_t *out)
{
    switch (gt) {
    case GT_GC_VANILLA:
    case GT_GC_DELUXE:
        *out = GC_PROFILE;
        break;
    case GT_GC_EPLUS:
        *out = EPLUS_PROFILE;
        break;
    default:
        *out = ACCF_PROFILE;
        break;
    }
    out->game_type = gt;
}

static bool id_in(const uint8_t *p, const char *const *ids)
{
    for (; *ids; ids++)
        if (!memcmp(p, *ids, 4)) return true;
    return false;
}

static unsigned be16(const uint8_t *p)
{
    return p[0] << 8 | p[1];
}

/* A raw 2 MB card image: the town file found through the card's live directory and block map (the copy with the
 * higher update counter), as an offset to its first block. -1 when there is none or its blocks aren't contiguous. */
static long raw_card_file(const uint8_t *d, const char *const *ids)
{
    enum { BLK = 0x2000, BLOCKS = 0x200000 / BLK, TOWN_BLOCKS = 0x72000 / BLK };
    const uint8_t *dir = d + ((int16_t)be16(d + 2 * BLK + 0x1FFA) > (int16_t)be16(d + BLK + 0x1FFA) ? 2 * BLK : BLK);
    const uint8_t *bat = d + ((int16_t)be16(d + 4 * BLK + 4) > (int16_t)be16(d + 3 * BLK + 4) ? 4 * BLK : 3 * BLK);
    for (int i = 0; i < 127; i++) {
        const uint8_t *e = dir + i * 0x40;
        if (!id_in(e, ids) || be16(e + 0x38) != TOWN_BLOCKS) continue;
        unsigned first = be16(e + 0x36);
        if (first < 5 || first + TOWN_BLOCKS > BLOCKS) return -1;
        for (unsigned b = first; b < first + TOWN_BLOCKS; b++)
            if (be16(bat + 0xA + (b - 5) * 2) != (b + 1 < first + TOWN_BLOCKS ? b + 1 : 0xFFFF)) return -1;
        return (long)first * BLK;
    }
    return -1;
}

bool ac_detect(const uint8_t *d, size_t n, game_type_t *gt, container_t *ct, int *start)
{
    static const char *const GC_IDS[] = {"GAFE", "GAFP", "GAFU", NULL};
    static const char *const EP_IDS[] = {"GAEJ", "GAEE", NULL};
    if (n == 0x40F340 || n == 0x47A0DA) {
        *gt = GT_WII_ACCF;
        *ct = CT_RAW;
        *start = 0;
        return true;
    }
    size_t idoff;
    container_t c;
    int gc_start, ep_start;
    switch (n) {
    case 0x72040:
        idoff = 0;
        c = CT_GCI;
        gc_start = 0x26040;
        ep_start = 0x10040;
        break;
    case 0x72150:
        idoff = 0x110;
        c = CT_GCS;
        gc_start = 0x26150;
        ep_start = 0x10150;
        break;
    case 0x200000: {
        long f;
        if ((f = raw_card_file(d, GC_IDS)) >= 0) {
            *gt = GT_GC_VANILLA;
            *ct = CT_GC_RAW;
            *start = f + 0x26000;
            return true;
        }
        if ((f = raw_card_file(d, EP_IDS)) >= 0) {
            *gt = GT_GC_EPLUS;
            *ct = CT_GC_RAW;
            *start = f + 0x10000;
            return true;
        }
        return false;
    }
    default:
        return false;
    }
    if (id_in(d + idoff, GC_IDS)) {
        *gt = GT_GC_VANILLA;
        *ct = c;
        *start = gc_start;
        return true;
    }
    if (id_in(d + idoff, EP_IDS)) {
        *gt = GT_GC_EPLUS;
        *ct = c;
        *start = ep_start;
        return true;
    }
    return false;
}

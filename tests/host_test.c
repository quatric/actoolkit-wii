/* Host-side checks of the save handler: cc -Wall -Isource tests/host_test.c source/save.c source/profiles.c
 * source/data_chars.c -o /tmp/ht */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "save.h"
#include "data.h"
#include "vff.h"

static ac_save_t *mk(size_t len, const char *id, size_t idoff)
{
    static ac_save_t s;
    uint8_t *b = calloc(1, len);
    if (id) memcpy(b + idoff, id, 4);
    ac_init(&s);
    assert(ac_load(&s, b, len, "x"));
    return &s;
}

/* A 2 MB card image whose live directory and block map are the backups (blocks 2 and 4), with the town file at
 * block `first` and, unless `gap`, its 57 blocks chained in order. */
static uint8_t *raw_card(const char *id, unsigned first, int gap)
{
    uint8_t *c = calloc(1, 0x200000);
    c[0x2000 + 0x1FFB] = 1, c[0x4000 + 0x1FFB] = 2; /* directory update counters */
    c[0x6000 + 5] = 1, c[0x8000 + 5] = 2;           /* block map update counters */
    memcpy(c + 0x2000, "GAFE", 4);                  /* a stale entry in the old directory */
    uint8_t *e = c + 0x4000 + 3 * 0x40;
    memcpy(e, id, 4);
    e[0x36] = first >> 8, e[0x37] = first, e[0x39] = 57;
    for (unsigned b = first; b < first + 57; b++) {
        unsigned nx = b + 1 < first + 57 ? b + 1 + (gap && b == first + 10) : 0xFFFF;
        c[0x8000 + 0xA + (b - 5) * 2] = nx >> 8, c[0x8000 + 0xA + (b - 5) * 2 + 1] = nx;
    }
    return c;
}

int main(void)
{
    { /* raw card images: the save is found through the live directory and block map */
        game_type_t gt;
        container_t ct;
        int st;
        uint8_t *c = raw_card("GAFE", 20, 0);
        assert(ac_detect(c, 0x200000, &gt, &ct, &st) && gt == GT_GC_VANILLA && ct == CT_GC_RAW &&
               st == 20 * 0x2000 + 0x26000);
        free(c);
        c = raw_card("GAEJ", 7, 0);
        assert(ac_detect(c, 0x200000, &gt, &ct, &st) && gt == GT_GC_EPLUS && st == 7 * 0x2000 + 0x10000);
        free(c);
        c = raw_card("GAFE", 20, 1); /* fragmented: refused rather than edited in the wrong blocks */
        assert(!ac_detect(c, 0x200000, &gt, &ct, &st));
        free(c);
    }
    char buf[128];
    /* ACCF */
    ac_save_t *s = mk(0x40F340, NULL, 0);
    { /* City Folk player fields that follow dPrivateData_c (the player block is that struct + 0x20) */
        ac_set_debt(s, 1, 123456);
        ac_set_bank(s, 1, 999999999);
        ac_set_wallet(s, 1, 99999);
        assert(ac_get_debt(s, 1) == 123456 && ac_get_bank(s, 1) == 999999999 && ac_get_wallet(s, 1) == 99999);
        assert(ac_u32(s, 0x86C0 + 0x20 + 0x1134 + 4) == 123456); /* mDebt, between mBells and mSavings */
        assert(ac_u32(s, 0x86C0 + 0x20 + 0x1134 + 8) == 999999999);
        ac_set_nook_points(s, 1, 0, 100);
        ac_set_nook_points(s, 1, 1, 70000);
        ac_set_nook_points(s, 1, 2, 300);
        assert(ac_get_points(s, 1) == 100 && ac_get_nook_points(s, 1, 1) == 65535 &&
               ac_get_nook_points(s, 1, 2) == 300);
        ac_set_hra_score(s, 1, 4242);
        assert(ac_get_hra_score(s, 1) == 4242 && ac_u32(s, 0x86C0 + 0x20 + 0x1124 + 8) == 4242);
        int m, d;
        ac_set_player_birthday(s, 1, 7, 21);
        assert(ac_get_player_birthday(s, 1, &m, &d) && m == 7 && d == 21);
        ac_set_tan(s, 1, 40); /* mTan is 0-15 */
        assert(ac_get_tan(s, 1) == 15 && ac_u8(s, 0x86C0 + 0x8418) == 15);
        ac_set_shoe_color(s, 1, 5);
        assert(ac_get_shoe_color(s, 1) == 5 && ac_u8(s, 0x86C0 + 0x8416) == 5 && ac_get_tan(s, 1) == 15);
        ac_w16(s, 0x683A6 + 8, 2009);
        assert(ac_money_tree_used(s, 2) && !ac_money_tree_used(s, 0));
        ac_reset_money_tree(s);
        assert(!ac_money_tree_used(s, 2));
        ac_set_clock_offset(s, -86400);
        assert(ac_get_clock_offset(s) == -86400 && (int32_t)ac_u32(s, 0x632E0) < 0);
        ac_set_clock_offset(s, 3600);
        assert(ac_get_clock_offset(s) == 3600);
        ac_set_visitor(s, 6, 3);
        assert(ac_get_visitor(s, 6) == 3 && ac_u8(s, 0x683D8 + 6) == 3);
        ac_set_bugoff_score(s, 88);
        assert(ac_get_bugoff_score(s) == 88 && ac_u32(s, 0x634F0 + 0x1F0) == 88);
        ac_set_fishing_size(s, 420);
        assert(ac_get_fishing_size(s) == 420 && ac_u32(s, 0x632F0 + 0x1F0) == 420);
        ac_set_perfect_days(s, -1);
        assert(ac_get_perfect_days(s) == -1 && ac_u8(s, 0x683C6) == 0xFF);
        ac_set_public_works_days(s, 255);
        assert(ac_get_public_works_days(s) == 255);
        ac_set_house_variant(s, 9);
        assert(ac_get_house_variant(s) == 4);
        { /* a villager's memory of a player is found by the player's id (dPersonalID_c: the town, then the player) */
            ac_write_string(s, 0x86C0 + 0x7EFA, "Ann", 8);
            ac_write_string(s, 0x86C0 + 0x7EE4, "Town", 8);
            ac_w16(s, 0x86C0 + 0x7EE2, 0x8123);
            ac_w16(s, 0x86C0 + 0x7EF8, 0x4321);
            assert(ac_player_exists(s, 1) && ac_villager_memory_of(s, 0, 1) < 0);
            for (int i = 0; i < 0x2C; i++)
                ac_w8(s, 0x21B20 + 0x2324 + 5 * 0x8C + 0x0C + i, ac_u8(s, 0x86C0 + 0x7EE2 + i));
            int fr = 0;
            assert(ac_villager_memory_of(s, 0, 1) == 5);
            ac_set_villager_friendship(s, 0, 1, -100);
            assert(ac_get_villager_friendship(s, 0, 1, &fr) == 5 && fr == -100 &&
                   ac_u8(s, 0x21B20 + 0x2324 + 5 * 0x8C + 0x88) == 0x9C);
            ac_set_villager_friendship(s, 0, 1, 500);
            ac_get_villager_friendship(s, 0, 1, &fr);
            assert(fr == 127);
            ac_w16(s, 0x21B20 + 0x2324 + 5 * 0x8C + 0x0C + 0x16, 0x1111); /* another player id */
            assert(ac_villager_memory_of(s, 0, 1) < 0);
            ac_set_villager_moving_out(s, 0, true);
            assert(ac_get_villager_moving_out(s, 0) && ac_u8(s, 0x21B20 + 0x3030) == 0x80);
            ac_w8(s, 0x21B20 + 0x3030, 0xC0);
            assert(!ac_get_villager_moving_out(s, 0)); /* moving in */
            ac_set_villager_moving_out(s, 0, false);
            assert(ac_u8(s, 0x21B20 + 0x3030) == 0);
            ac_set_villager_held(s, 0, 0x9000);
            assert(ac_get_villager_held(s, 0) == 0x9000 && ac_u16(s, 0x21B20 + 0x3008) == 0x9000);
        }
        ac_set_town_flag(s, 9, true);
        ac_set_town_flag(s, 63, true);
        assert(ac_get_town_flag(s, 9) && ac_u8(s, 0x735C3 + 1) == 2 &&
               ac_u8(s, 0x735C3 + 7) == 0x80); /* bit n % 8, low first */
        ac_set_town_flag(s, 9, false);
        assert(!ac_get_town_flag(s, 9) && !ac_get_town_flag(s, 64));
        ac_set_player_flag(s, 1, 0, 41, true);
        ac_set_player_flag(s, 1, 3, 127, true);
        ac_set_player_flag(s, 1, 1, 128, true);
        assert(ac_get_player_flag(s, 1, 0, 41) && ac_u8(s, 0x86C0 + 0x866B + 5) == 2);
        assert(ac_get_player_flag(s, 1, 3, 127) && ac_u8(s, 0x86C0 + 0x869F + 15) == 0x80 &&
               !ac_get_player_flag(s, 1, 1, 128));
    }
    { /* a villager model block gets a valid trailer CRC, whatever it came with (the Deluxe blocks' are wrong) */
        static uint8_t model[0x1824];
        memcpy(model + 5, "bres", 4);
        model[100] = 0x5A;
        memset(model + 0x1820, 0xEE, 4);
        assert(ac_write_villager_model(s, 3, model));
        size_t b = 0x21B20 + 3 * 0x3040;
        assert(s->data[b + 100] == 0x5A);
        uint32_t c = 0x04201018; /* crc32 seeded 0x04201018, as the vanilla blocks carry */
        for (int i = 0; i < 0x1820; i++) {
            c ^= s->data[b + i];
            for (int k = 0; k < 8; k++)
                c = (c & 1) ? (c >> 1) ^ 0xEDB88320u : c >> 1;
        }
        assert(ac_u32(s, b + 0x1820) == (uint32_t)~c);
    }
    { /* houses: floor f, half h of house n at 0x6DE6C + n*0x15C0 + f*0x458 + h*0x200, as the Linux editor reads them */
        uint16_t room[256] = {0x1234};
        assert(ac_house_room_size(s) == 256);
        ac_set_house_room(s, 2, 3, room, 256);
        assert(ac_u16(s, 0x6DE6C + 2 * 0x15C0 + 1 * 0x458 + 0x200) == 0x1234);
        assert(ac_get_house_room(s, 2, 3, room) == 256 && room[0] == 0x1234);
    }
    { /* NPC_Tool 0.4b's villager fields: rename (matching languages + second array), birthday, current room, gifts */
        size_t b = 0x21B20 + 4 * 0x3040;
        ac_write_utf16(s, b + 0x1846, "Bob", 8, 18); /* JPN differs */
        for (int i = 1; i < 7; i++)
            ac_write_utf16(s, b + 0x1846 + i * 18, "Rex", 8, 18);
        ac_write_utf16(s, b + 0x1846 + 4 * 18, "Rexou", 8, 18); /* FRA differs */
        ac_set_villager_name(s, 4, "Mia");
        ac_get_villager_name(s, 4, buf, sizeof buf);
        assert(!strcmp(buf, "Mia") && s->data[b + 0x1847] == 'B' && s->data[b + 0x1846 + 4 * 18 + 1] == 'R');
        assert(s->data[b + 0x2278 + 2 * 18 + 1] == 'M' && s->data[b + 0x2278 + 4 * 18 + 1] == 0);
        int m, d;
        ac_set_villager_birthday(s, 4, 12, 25);
        assert(ac_get_villager_birthday(s, 4, &m, &d) && m == 12 && d == 25 && s->data[b + 0x19B3] == 12);
        ac_set_villager_item(s, 4, 2, 0x2701);
        assert(ac_u16(s, b + 0x182A) == 0x2701 && ac_u16(s, b + 0x3004) == 0x2701);
        uint16_t g[4] = {0x1111, 0x2222, 0xFFF1, 0xFFF1};
        ac_set_villager_gifts(s, 4, g);
        assert(ac_u16(s, b + 0x2FFE) == 0x2222 && ac_get_villager_state(s, 4) == 0);
    }
    { /* an official DLC item (preserved BITM) lands in its slot with its real code: 0x9000 + 4 * id = 0xA130 */
        FILE *f = fopen("tools/dlc_items/sporty wall.bitm", "rb");
        static uint8_t b[0x2000];
        assert(f && fread(b, 1, sizeof b, f) == sizeof b);
        fclose(f);
        assert(!ac_dlc_valid(s, 0) && ac_import_dlc(s, 0, b, sizeof b));
        assert(ac_dlc_valid(s, 0) && ac_dlc_item_code(s, 0) == 0xA130 && ac_find_empty_dlc_slot(s) == 1);
        assert(ac_dlc_slot_for_code(s, 0xA132) == 0 && ac_dlc_slot_for_code(s, 0xA134) == -1);
        /* given to a player: only into an empty pocket, and not twice */
        uint16_t pk[15];
        for (int i = 0; i < 15; i++)
            pk[i] = i == 3 ? 0xFFF1 : 0x2000 + i;
        ac_set_pockets(s, 0, pk, 15);
        assert(ac_give_dlc_to_pockets(s, 0) == 1 && ac_give_dlc_to_pockets(s, 0) == 0);
        ac_get_pockets(s, 0, pk);
        assert(pk[3] == 0xA130 && pk[2] == 0x2002);
        ac_clear_dlc_slot(s, 0);
    }
    assert(ac_is_accf(s));
    ac_set_wallet(s, 0, 12345);
    assert(ac_get_wallet(s, 0) == 12345);
    ac_set_wallet(s, 0, 999999);
    assert(ac_get_wallet(s, 0) == 99999);
    ac_write_string(s, ac_player_offset(s, 1) + s->prof.p_name, "Tom", 8);
    ac_get_player_name(s, 1, buf, sizeof buf);
    assert(!strcmp(buf, "Tom"));
    { /* a town-name copy tied to another player's special byte must be renamed too */
        size_t po = ac_player_offset(s, 0);
        s->data[po + 0x7EE2] = 0x12, s->data[po + 0x7EE3] = 0x34;
        ac_write_string(s, po + s->prof.p_town_name, "Old", 8);
        memcpy(s->data + 0x30000, s->data + po + 0x7EE2, 18);
        s->data[0x30012] = 7;
        memcpy(s->data + 0x40000, s->data + po + s->prof.p_town_name, 16); /* name then id, as a global copy might be */
        memcpy(s->data + 0x40010, s->data + po + 0x7EE2, 2);
        assert(ac_update_town_name(s, 0, "Newtown") >= 3);
        assert(s->data[0x40001] == 'N' && s->data[0x40010] == 0x12);
        ac_get_town_name(s, 0, buf, sizeof buf);
        assert(!strcmp(buf, "Newtown") && s->data[0x30002] == 0 && s->data[0x30003] == 'N' && s->data[0x30012] == 7);
    }
    ac_set_town_name(s, "Nook", 0); /* the town name reaches the edited player even if the save looks empty */
    ac_get_town_name(s, 0, buf, sizeof buf);
    assert(!strcmp(buf, "Nook"));
    ac_update_all_crc(s);
    assert(ac_check_all_crc(s, buf, sizeof buf) == 0);
    ac_set_wallet(s, 2, 5);
    assert(ac_check_all_crc(s, buf, sizeof buf) >= 1);
    uint8_t px[32][32], px2[32][32];
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++)
            px[y][x] = (x * 7 + y * 3) & 15;
    assert(ac_set_pattern_pixels(s, 0, 3, px) && ac_get_pattern_pixels(s, 0, 3, px2) && !memcmp(px, px2, sizeof px));
    ac_create_dlc_entry(s, 5, "Thing", 0x123, 50, 1, 0, 16, -1);
    assert(ac_dlc_valid(s, 5) && ac_dlc_item_code(s, 5) == 0x123 * 4 + 0x9000);
    ac_dlc_name(s, 5, 1, buf, sizeof buf);
    assert(!strcmp(buf, "Thing"));
    ac_fill_museum(s, 1);
    uint8_t m[64];
    assert(ac_get_museum(s, MUSEUM_FISH, m) == 64 && m[0] == 2);
    ac_set_resident_id(s, 3, 7);
    assert(ac_get_resident_id(s, 3) == 7);
    ac_set_resident_id(s, 3, 0xFFFF);
    assert(ac_get_resident_id(s, 3) == 0xFFFF);
    /* town map: acre after acre; grass in 8x4 blocks within an acre (ACToolkit 1.3, ACSE) */
    assert(ac_town_tile_index(17, 1) == 256 + 16 + 1 && ac_town_tile_index(0, 16) == 5 * 256);
    assert(ac_grass_index(0, 0) == 0 && ac_grass_index(8, 0) == 32 && ac_grass_index(0, 4) == 64 &&
           ac_grass_index(9, 5) == 64 + 32 + 8 + 1);
    {
        bool seen[6400] = {0};
        for (int y = 0; y < 80; y++)
            for (int x = 0; x < 80; x++)
                assert(!seen[ac_grass_index(x, y)]), seen[ac_grass_index(x, y)] = true;
    }
    ac_set_town_item(s, ac_town_tile_index(3, 3), 0x1D);   /* apple tree, 0 fruit */
    ac_set_town_item(s, ac_town_tile_index(4, 3), 0x00C0); /* a wilted flower */
    assert(ac_town_task(s, TASK_REPLENISH_FRUIT) >= 1 && ac_town_item(s, ac_town_tile_index(3, 3)) == 0x20);
    assert(ac_town_task(s, TASK_REVIVE_FLOWERS) >= 1 && ac_town_item(s, ac_town_tile_index(4, 3)) == 0xA0);
    {
        static uint8_t lay[AC_TOWN_LAYOUT_SIZE], lay2[AC_TOWN_LAYOUT_SIZE];
        ac_set_grass(s, ac_grass_index(9, 5), 77);
        assert(ac_export_town_layout(s, lay) && lay[5 * 80 + 9] == 77 && lay[7470 + 2 * (3 * 80 + 3) + 1] == 0x20);
        assert(ac_import_town_layout(s, lay) && ac_export_town_layout(s, lay2) && !memcmp(lay, lay2, sizeof lay));
    }
    ac_set_native_fruit(s, 3);
    assert(ac_get_native_fruit(s) == 3 && ac_u16(s, 0x683C2) == 0x900C);
    /* patterns: sets, the four image copies, palette number at 0x86F */
    assert(ac_pattern_sets(s) == 10 && ac_pattern_set_count(s, 4) == 10 && ac_pattern_set_count(s, 9) == 64);
    {
        size_t len, off = ac_pattern_block(s, 5, 1, &len);
        assert(off == 0x5EC80 + 0x880 && len == 0x880);
        assert(ac_pattern_block(s, 7, 2, &len) == 0x74060 + 0x22020 + 2 * 0x880);
        assert(ac_pattern_block(s, 4, 3, &len) == 0x21B20 + 3 * 0x3040 + 0x19C0);
        uint8_t px[32][32], back[32][32], rgb[16][3];
        for (int y = 0; y < 32; y++)
            for (int x = 0; x < 32; x++)
                px[y][x] = (x + y) & 15;
        ac_set_pattern_pixels(s, 5, 1, px);
        assert(ac_get_pattern_pixels(s, 5, 1, back) && !memcmp(px, back, sizeof px));
        for (int k = 1; k < 4; k++)
            assert(!memcmp(s->data + off, s->data + off + k * 0x200, 0x200));
        ac_set_pattern_palette_index(s, 5, 1, 2);
        assert(s->data[off + 0x86F] == 2 && ac_get_pattern_palette_index(s, 5, 1) == 2);
        ac_get_pattern_palette_rgb(s, 5, 1, rgb);
        assert(rgb[1][0] == ((cf_pattern_palettes[2][0] >> 16) & 0xFF) && !memcmp(rgb[0], rgb[1], 3));
        ac_set_pattern_town(s, 5, 1, "Oak");
        ac_get_pattern_town(s, 5, 1, buf, sizeof buf);
        assert(!strcmp(buf, "Oak") && s->data[off + 0x823] == 'O');
    }
    /* GC */
    s = mk(0x72040, "GAFE", 0);
    assert(ac_is_gc(s) && s->save_start == 0x26040);
    ac_write_string(s, ac_player_offset(s, 0) + s->prof.p_name, "Nook", 8);
    ac_get_player_name(s, 0, buf, sizeof buf);
    assert(!strcmp(buf, "Nook") && ac_player_exists(s, 0));
    ac_set_turnip_pattern(s, 2);
    assert(ac_get_turnip_pattern(s) == 2 && !ac_set_turnip_pattern(s, 3));
    ac_set_native_fruit(s, 4);
    ac_set_weather(s, 2);
    ac_set_train_station(s, 9);
    assert(ac_get_native_fruit(s) == 4 && ac_u16(s, s->save_start + 0x20688) == 0x2804);
    assert(ac_get_weather(s) == 2 && ac_get_train_station(s) == 9 && ac_u8(s, s->save_start + 0x20F18) == 9);
    /* the island (ACSE): one on Animal Crossing; its islander is villager slot 16, inside the island */
    assert(ac_island_count(s) == 1 && ac_islander_slot(s, 0) == 15);
    ac_set_resident_id(s, 15, 0xE012);
    assert(ac_u16(s, s->save_start + 0x23440 + s->prof.v_id) == 0xE012 && ac_get_resident_id(s, 15) == 0xE012);
    assert(ac_u16(s, s->save_start + 0x17438 + 15 * 0x988 + s->prof.v_id) == 0); /* not the old, wrong place */
    ac_set_island_item(s, 0, 256 + 3 * 16 + 4, 0x2105);
    assert(ac_u16(s, s->save_start + 0x22554 + (256 + 52) * 2) == 0x2105);
    ac_toggle_island_buried(s, 0, 20, 3);
    assert(ac_island_buried(s, 0, 20, 3) && ac_u16(s, s->save_start + 0x23DC8 + (16 + 3) * 2) == 1 << 4);
    ac_set_island_acre(s, 0, 1, 0x0594);
    assert(ac_get_island_acre(s, 0, 1) == 0x0594 && ac_u16(s, s->save_start + 0x17422) == 0x0594);
    {
        uint16_t cab[256] = {0x1234};
        ac_set_island_cabana(s, 0, cab, 256);
        assert(ac_u16(s, s->save_start + 0x22960) == 0x1234);
    }
    ac_set_island_name_at(s, 0, "Isle");
    ac_get_island_name(s, buf, sizeof buf);
    assert(!strcmp(buf, "Isle") && ac_island_bought(s, 0) == -1);
    ac_update_all_crc(s);
    assert(ac_check_all_crc(s, buf, sizeof buf) == 0);
    { /* GC house floors start at +0x38 (mailbox after them at +0x1A30) */
        uint16_t room[256] = {0x1357};
        ac_set_house_room(s, 1, 2, room, 256);
        assert(ac_u16(s, s->save_start + 0x9CE8 + 0x26B0 + 0x38 + 2 * 0x8A8) == 0x1357);
    }
    /* e+ */
    s = mk(0x72040, "GAEJ", 0);
    assert(ac_is_eplus(s) && s->save_start == 0x10040);
    ac_write_string(s, ac_player_offset(s, 0) + s->prof.p_name, "ゆうき", 6);
    ac_get_player_name(s, 0, buf, sizeof buf);
    assert(!strcmp(buf, "ゆうき"));
    /* e+: an island a player at 0xC560 + 0x3860 * player; islanders are villager slots 16-19 */
    assert(ac_island_count(s) == 4 && ac_villager_count(s) == 19 && ac_pattern_sets(s) == 5 &&
           ac_pattern_set_count(s, 4) == 4);
    ac_set_island_name_at(s, 2, "Kai");
    ac_get_island_name_at(s, 2, buf, sizeof buf);
    assert(!strcmp(buf, "Kai") && s->data[s->save_start + 0xC560 + 2 * 0x3860] != 0);
    ac_set_island_bought(s, 2, true);
    assert(ac_island_bought(s, 2) == 1 && ac_island_bought(s, 1) == 0);
    ac_set_island_acre(s, 2, 0, 3);
    assert(ac_get_island_acre(s, 2, 0) == 3 && ac_u8(s, s->save_start + 0xC560 + 2 * 0x3860 + 0x15E0) == 3);
    ac_set_resident_id(s, ac_islander_slot(s, 2), 0x1234);
    assert(ac_u16(s, s->save_start + 0xC560 + 2 * 0x3860 + 0xF20 + s->prof.v_id) == 0x1234);
    {
        size_t len;
        assert(ac_pattern_block(s, 4, 1, &len) == s->save_start + 0xC560 + 0x3860 + 0xD00);
    }
    { /* e+ houses are 0x3860 apart, rooms at +0x30; a room edit leaves the islands alone */
        uint16_t room[256];
        for (int i = 0; i < 256; i++)
            room[i] = 0x2468;
        ac_get_island_name_at(s, 0, buf, sizeof buf);
        char isl[32];
        snprintf(isl, sizeof isl, "%s", buf);
        for (int r = 0; r < 3; r++)
            ac_set_house_room(s, 1, r, room, 256);
        assert(ac_u16(s, s->save_start + 0xA340 + 0x3860 + 0x30) == 0x2468);
        ac_get_island_name_at(s, 0, buf, sizeof buf);
        assert(!strcmp(buf, isl));
    }
    { /* VFF: a game_data.bin written with a long name reads back, replaces cleanly, and is refused when it can't fit */
        enum { CS = 512, CNT = 64, TSZ = 512, TOTAL = 32 + 2 * TSZ + 4096 + CS * (CNT - 2) };
        static uint8_t vff[TOTAL], data[18304], data2[3000], big[60 * CS], *got;
        vff[0] = 'V', vff[1] = 'F', vff[2] = 'F', vff[3] = ' ';
        vff[4] = 0xFE, vff[5] = 0xFF, vff[6] = 1;
        vff[8] = 0, vff[9] = 0, vff[10] = (CNT * CS) >> 8, vff[11] = (CNT * CS) & 0xFF, vff[12] = 0, vff[13] = CS / 16;
        for (size_t i = 0; i < sizeof data; i++)
            data[i] = (uint8_t)(i * 7 + 1);
        memset(data2, 0xA5, sizeof data2);
        const char *err = "";
        size_t n = 0;
        assert(vff_put(vff, sizeof vff, "game_data.bin", data, sizeof data, &err));
        got = vff_get(vff, sizeof vff, "GAME_DATA.BIN", &n);
        assert(got && n == sizeof data && !memcmp(got, data, n));
        free(got);
        assert(!memcmp(vff + 32, vff + 32 + TSZ, TSZ));                               /* both FAT copies agree */
        assert(vff_put(vff, sizeof vff, "game_data.bin", data2, sizeof data2, &err)); /* smaller replacement */
        got = vff_get(vff, sizeof vff, "game_data.bin", &n);
        assert(got && n == sizeof data2 && !memcmp(got, data2, n));
        free(got);
        assert(!vff_put(vff, sizeof vff, "big.bin", big, sizeof big, &err)); /* more than is free */
        got = vff_get(vff, sizeof vff, "game_data.bin", &n);
        assert(got && n == sizeof data2); /* the refused write left the volume alone */
        free(got);
    }
    puts("host tests ok");
    return 0;
}

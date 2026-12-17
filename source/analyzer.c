/* The slot analyzer: a port of slot_analyzer.py from ACToolkit (Linux). */
#include <stdio.h>
#include <string.h>

#include "analyzer.h"

static void add(slot_info_t *a, int *n, const char *name, int total, int used)
{
    if (*n < AN_MAX) a[(*n)++] = (slot_info_t){name, total, used};
}

static int count_ne(const uint16_t *v, int n, int x)
{
    int c = 0;
    for (int i = 0; i < n; i++)
        c += v[i] != x;
    return c;
}

void ac_analyze(ac_save_t *s, analysis_t *r)
{
    static uint16_t buf[8192];
    uint8_t m[64];
    memset(r, 0, sizeof(*r));
    bool gc = ac_is_gc(s);
    int empty = s->prof.empty_item, n;

    n = s->prof.town_item_count;
    for (int i = 0; i < n; i++)
        buf[i] = ac_town_item(s, i);
    add(r->global, &r->nglobal, "Town Items", n, count_ne(buf, n, empty));
    n = s->prof.acre_count;
    for (int i = 0; i < n; i++)
        buf[i] = ac_acre(s, i);
    add(r->global, &r->nglobal, "Acres", n, count_ne(buf, n, 0));
    n = ac_villager_count(s);
    int used = 0;
    for (int i = 0; i < n; i++)
        used += ac_get_resident_id(s, i) != 0xFFFF;
    add(r->global, &r->nglobal, "Villager Slots", n, used);

    if (!gc) {
        n = ac_get_lost_found(s, buf);
        add(r->global, &r->nglobal, "Lost & Found", n, count_ne(buf, n, empty));
        n = ac_get_recycle_bin(s, buf);
        add(r->global, &r->nglobal, "Recycle Bin", n, count_ne(buf, n, empty));
        n = ac_get_nook_items(s, buf);
        add(r->global, &r->nglobal, "Nook's Store", n, count_ne(buf, n, empty));
        int x, y;
        used = 0;
        for (int i = 0; i < AC_BUILDING_COUNT; i++) {
            ac_get_building(s, i, &x, &y);
            used += x || y;
        }
        add(r->global, &r->nglobal, "Buildings", AC_BUILDING_COUNT, used);
        used = 0;
        for (int i = 0; i < AC_SIGN_COUNT; i++) {
            ac_get_sign(s, i, &x, &y);
            used += x || y;
        }
        add(r->global, &r->nglobal, "Signs", AC_SIGN_COUNT, used);
        used = 0;
        for (int i = 0; i < s->prof.grass_data_size; i++)
            used += ac_get_grass(s, i) != 0;
        add(r->global, &r->nglobal, "Grass Tiles (Worn)", s->prof.grass_data_size, used);
        static const char *const MN[] = {"Museum: Fossils", "Museum: Fish", "Museum: Insects", "Museum: Art"};
        for (int k = 0; k < MUSEUM_KINDS; k++) {
            n = ac_get_museum(s, k, m);
            used = 0;
            for (int i = 0; i < n; i++)
                used += m[i] != 0;
            add(r->global, &r->nglobal, MN[k], n, used);
        }
        add(r->global, &r->nglobal, "DLC Slots", DLC_SLOT_COUNT, ac_dlc_count(s));
    }

    for (int p = 0; p < 4; p++) {
        if (!ac_player_exists(s, p)) continue;
        int pi = r->nplayers++;
        r->players[pi].index = p;
        ac_get_player_name(s, p, r->players[pi].name, sizeof r->players[pi].name);
        if (!r->players[pi].name[0]) snprintf(r->players[pi].name, sizeof r->players[pi].name, "Player %d", p);
        slot_info_t *c = r->players[pi].cat;
        int *nc = &r->players[pi].ncat;
        n = ac_get_pockets(s, p, buf);
        add(c, nc, "Pockets", n, count_ne(buf, n, empty));
        if (gc) continue;
        n = ac_get_drawers(s, p, buf);
        add(c, nc, "Drawers", n, count_ne(buf, n, empty));
        int total = 0;
        used = 0;
        for (int room = 0; room < s->prof.room_count; room++) {
            n = ac_get_house_room(s, p, room, buf);
            total += n;
            used += count_ne(buf, n, empty);
        }
        add(c, nc, "House Items", total, used);
        add(c, nc, "Letters", 10, ac_letter_count(s, p));
        used = 0;
        char t[64];
        for (int i = 0; i < 8; i++) {
            ac_get_pattern_title(s, p, i, t, sizeof t);
            char *q = t;
            while (*q == ' ')
                q++;
            used += *q != 0;
        }
        add(c, nc, "Patterns", 8, used);
        bool bits[80];
        n = ac_get_encyclopedia_fish(s, p, bits);
        used = 0;
        for (int i = 0; i < n; i++)
            used += bits[i];
        add(c, nc, "Encyclopedia: Fish", n, used);
        n = ac_get_encyclopedia_insects(s, p, bits);
        used = 0;
        for (int i = 0; i < n; i++)
            used += bits[i];
        add(c, nc, "Encyclopedia: Insects", n, used);
        int ct = 0, cu = 0;
        for (int i = 0; i < ac_catalog_range_count; i++) {
            ct += (ac_catalog_ranges[i].end - ac_catalog_ranges[i].start) / 4 + 1;
            cu += ac_catalog_total(s, p, ac_catalog_ranges[i].start, ac_catalog_ranges[i].end);
        }
        add(c, nc, "Catalog", ct, cu);
    }
}

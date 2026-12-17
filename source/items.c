#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "data.h"
#include "items.h"
#include "ui.h"

static const item_name_t *find_accf(int code)
{
    int lo = 0, hi = accf_item_count - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (accf_items[m].code == code) return &accf_items[m];
        if (accf_items[m].code < code)
            lo = m + 1;
        else
            hi = m - 1;
    }
    return NULL;
}
static const gc_item_name_t *find_gc(int code)
{
    int lo = 0, hi = gc_item_count - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (gc_items[m].code == code) return &gc_items[m];
        if (gc_items[m].code < code)
            lo = m + 1;
        else
            hi = m - 1;
    }
    return NULL;
}

/* the official DLC items: not in the game's own item list, so named from their BITM (item code 0x9000 + 4 * id) */
static const official_dlc_item_t *find_dlc(int code)
{
    for (int i = 0; i < official_dlc_item_count; i++)
        if (official_dlc_items[i].code == (code & ~3)) return &official_dlc_items[i];
    return NULL;
}

/* Is this a DLC item's code? The known items, and the blocks of 16 codes EZ_DLC_Install treats as DLC */
static bool dlc_code(int code)
{
    static const uint16_t blocks[][2] = {
        {0xAEB0, 0xAEEC}, {0xAD70, 0xADAC}, {0xC840, 0xC87C}, {0xCFA0, 0xCFDC}, {0xCA00, 0xCA7C}};
    code &= 0xFFFC;
    for (unsigned i = 0; i < sizeof blocks / sizeof *blocks; i++)
        if (code >= blocks[i][0] && code <= blocks[i][1]) return true;
    return find_dlc(code) != NULL;
}

/* EZ_DLC_Install's check before saving: a DLC item lying around (pockets, hat, dresser, town, house, Nook's, lost and
 * found, recycling) with no DLC slot that holds it makes the game crash or freeze when it meets it */
int ac_dlc_orphans(const ac_save_t *s, char *out, size_t n)
{
    if (!s->prof.has_dlc) return 0;
    static uint16_t buf[6400];
    size_t o = 0;
    int found = 0;
    if (n) out[0] = 0;
#define CHECK(where, k)                                                                                                \
    for (int i_ = 0; i_ < (k); i_++)                                                                                   \
        if (buf[i_] != s->prof.empty_item && dlc_code(buf[i_]) && ac_dlc_slot_for_code(s, buf[i_]) < 0) {              \
            found++;                                                                                                   \
            if (o + 40 < n) o += snprintf(out + o, n - o, "%04X in %s\n", buf[i_], where);                             \
        }
    char w[48];
    for (int p = 0; p < 4; p++) {
        if (!ac_player_exists((ac_save_t *)s, p)) continue;
        int k = ac_get_pockets(s, p, buf);
        snprintf(w, sizeof w, "player %d's pockets", p + 1);
        CHECK(w, k);
        k = ac_get_drawers(s, p, buf);
        snprintf(w, sizeof w, "player %d's dresser", p + 1);
        CHECK(w, k);
    }
    for (int i = 0; i < s->prof.town_item_count && i < 6400; i++)
        buf[i] = ac_town_item(s, i);
    CHECK("the town", s->prof.town_item_count < 6400 ? s->prof.town_item_count : 6400);
    for (int h = 0; h < s->prof.house_count; h++)
        for (int r = 0; r < s->prof.room_count; r++) {
            int k = ac_get_house_room(s, h, r, buf);
            snprintf(w, sizeof w, "house %d, room %d", h + 1, r + 1);
            CHECK(w, k);
        }
    {
        int k = ac_get_lost_found(s, buf);
        CHECK("lost and found", k);
    }
    {
        int k = ac_get_recycle_bin(s, buf);
        CHECK("the recycle bin", k);
    }
    {
        int k = ac_get_nook_items(s, buf);
        CHECK("Nook's store", k);
    }
#undef CHECK
    return found;
}

const char *ac_item_name(const ac_save_t *s, int code, char *tmp, size_t n)
{
    if (ac_is_gc(s)) {
        const gc_item_name_t *g = find_gc(code);
        if (g) return g->name;
    } else {
        const item_name_t *a = find_accf(code);
        if (a) return a->name;
        int slot = dlc_code(code) ? ac_dlc_slot_for_code(s, code) : -1; /* this save's own item first */
        if (slot >= 0) {
            ac_dlc_name(s, slot, 1, tmp, n);
            if (tmp[0]) return tmp;
        }
        const official_dlc_item_t *d = find_dlc(code);
        if (d) return d->name;
    }
    snprintf(tmp, n, "(unknown 0x%04X)", code & 0xFFFF);
    return tmp;
}

int ac_item_category(const ac_save_t *s, int code)
{
    if (ac_is_gc(s)) return -1;
    const item_name_t *a = find_accf(code);
    return a ? a->cat : -1;
}

/* ---------------------------------------------------------------- picker */

typedef struct {
    uint16_t code;
    uint8_t cat;
    const char *name;
} entry_t;
typedef struct {
    const ac_save_t *s;
    entry_t *all;
    int nall;
    int *shown;
    int nshown;
} pick_t;

static void pick_row(int i, char *out, size_t n, void *ctx)
{
    pick_t *p = ctx;
    const entry_t *e = &p->all[p->shown[i]];
    if (ac_is_gc(p->s))
        snprintf(out, n, "%04X %s", e->code, e->name);
    else
        snprintf(out, n, "%04X %-28.28s %s", e->code, e->name, accf_category_names[e->cat]);
}

static bool icontains(const char *hay, const char *needle)
{
    size_t nl = strlen(needle);
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < nl && hay[i] && tolower((uint8_t)hay[i]) == tolower((uint8_t)needle[i]))
            i++;
        if (i == nl) return true;
    }
    return !nl;
}

static void refilter(pick_t *p, int cat, const char *q)
{
    p->nshown = 0;
    for (int i = 0; i < p->nall; i++) {
        if (cat >= 0 && p->all[i].cat != cat) continue;
        if (q[0] && !icontains(p->all[i].name, q)) continue;
        p->shown[p->nshown++] = i;
    }
}

bool pick_item(const ac_save_t *s, const char *title, int cur, int *out)
{
    pick_t p = {.s = s};
    int cap = (ac_is_gc(s) ? gc_item_count : accf_item_count + official_dlc_item_count) + 2;
    p.all = malloc(cap * sizeof(entry_t));
    p.shown = malloc(cap * sizeof(int));
    if (!p.all || !p.shown) {
        free(p.all);
        free(p.shown);
        return false;
    }
    if (ac_is_gc(s)) {
        for (int i = 0; i < gc_item_count; i++)
            p.all[p.nall++] = (entry_t){gc_items[i].code, 0, gc_items[i].name};
    } else {
        for (int i = 0; i < accf_item_count; i++)
            p.all[p.nall++] = (entry_t){accf_items[i].code, accf_items[i].cat, accf_items[i].name};
        int special = 0;
        for (int c = 0; c < accf_category_count; c++)
            if (!strcmp(accf_category_names[c], "special")) special = c;
        for (int i = 0; i < official_dlc_item_count; i++)
            if (!find_accf(official_dlc_items[i].code))
                p.all[p.nall++] = (entry_t){official_dlc_items[i].code, special, official_dlc_items[i].name};
    }
    int cat = -1;
    char q[24] = "";
    bool ok = false;
    refilter(&p, cat, q);
    int start = 0;
    for (int i = 0; i < p.nshown; i++)
        if (p.all[p.shown[i]].code == cur) {
            start = i;
            break;
        }
    for (;;) {
        char t[96], hint[120];
        snprintf(t, sizeof t, "%s  [%s%s%s%s]", title,
                 ac_is_gc(s) ? "all"
                 : cat < 0   ? "all"
                             : accf_category_names[cat],
                 q[0] ? " / \"" : "", q, q[0] ? "\"" : "");
        snprintf(hint, sizeof hint, "A:Pick B:Cancel %s1:Search 2:Hex code", ac_is_gc(s) ? "" : "+/-:Category ");
        /* the picker searches item names itself (HOME too), so the list's own search stays off */
        u32 key;
        int r = ui_list(t, p.nshown, pick_row, &p, start, hint, UI_PLUS | UI_MINUS | UI_ONE | UI_TWO | UI_HOME, &key);
        if (key & UI_PLUS && !ac_is_gc(s))
            cat = cat + 1 >= accf_category_count ? -1 : cat + 1;
        else if (key & UI_MINUS && !ac_is_gc(s))
            cat = cat < 0 ? accf_category_count - 1 : cat - 1;
        else if (key & (UI_ONE | UI_HOME)) {
            if (!ui_text("Search item names", q, 20)) q[0] = q[0];
        } else if (key & UI_TWO) {
            uint32_t v = cur & 0xFFFF;
            if (ui_hex("Item code", "Enter the item code", &v, 4)) {
                *out = v;
                ok = true;
                break;
            }
            continue;
        } else {
            if (r >= 0) {
                *out = p.all[p.shown[r]].code;
                ok = true;
            }
            break;
        }
        refilter(&p, cat, q);
        start = 0;
    }
    free(p.all);
    free(p.shown);
    return ok;
}

/* ---------------------------------------------------------------- villagers */

const char *ac_npc_name(const ac_save_t *s, int id, char *tmp, size_t n)
{
    if (id == 0xFFFF || (ac_is_gc(s) && id == 0)) return "(empty)";
    if (ac_is_gc(s)) {
        for (int i = 0; i < gc_villager_count; i++)
            if (gc_villagers[i].id == id) return gc_villagers[i].name;
        for (int i = 0; i < gc_special_npc_count; i++)
            if (gc_special_npcs[i].id == id) return gc_special_npcs[i].name;
    } else {
        for (int i = 0; i < accf_vanilla_npc_count; i++)
            if (accf_vanilla_npcs[i].id == id) return accf_vanilla_npcs[i].name;
        for (int i = 0; i < accf_deluxe_npc_count; i++)
            if (accf_deluxe_npcs[i].id == id) return accf_deluxe_npcs[i].name;
    }
    snprintf(tmp, n, "(unknown 0x%04X)", id & 0xFFFF);
    return tmp;
}

typedef struct {
    int id;
    const char *name;
    int species, pers;
} npc_row_t; /* species -1: not known */

static void npc_row(int i, char *out, size_t n, void *ctx)
{
    npc_row_t *r = ctx;
    if (r[i].id == 0xFFFF)
        snprintf(out, n, "(empty slot)");
    else if (r[i].species >= 0 && r[i].species < species_count && r[i].pers >= 0 && r[i].pers < personality_count)
        snprintf(out, n, "%04X %-14s %-9s %s", r[i].id, r[i].name, species_names[r[i].species],
                 personality_names[r[i].pers]);
    else
        snprintf(out, n, "%04X %s", r[i].id, r[i].name);
}

bool pick_npc(const ac_save_t *s, int cur, int *out)
{
    int cap = gc_villager_count + gc_special_npc_count + accf_vanilla_npc_count + accf_deluxe_npc_count + 1, n = 0;
    npc_row_t *r = malloc(cap * sizeof *r);
    if (!r) return false;
    r[n++] = (npc_row_t){0xFFFF, "(empty)", -1, -1};
    if (ac_is_gc(s)) {
        for (int i = 0; i < gc_villager_count; i++)
            r[n++] = (npc_row_t){gc_villagers[i].id, gc_villagers[i].name, -1, -1};
        for (int i = 0; i < gc_special_npc_count; i++)
            r[n++] = (npc_row_t){gc_special_npcs[i].id, gc_special_npcs[i].name, -1, -1};
    } else {
        for (int i = 0; i < accf_vanilla_npc_count; i++)
            r[n++] = (npc_row_t){accf_vanilla_npcs[i].id, accf_vanilla_npcs[i].name, accf_vanilla_npcs[i].species,
                                 accf_vanilla_npcs[i].personality};
        for (int i = 0; i < accf_deluxe_npc_count; i++)
            r[n++] = (npc_row_t){accf_deluxe_npcs[i].id, accf_deluxe_npcs[i].name, accf_deluxe_npcs[i].species,
                                 accf_deluxe_npcs[i].personality};
    }
    int start = 0;
    for (int i = 0; i < n; i++)
        if (r[i].id == cur) start = i;
    int pick = ui_list("Choose a villager (search: name, species or personality)", n, npc_row, r, start,
                       "A: Choose  B: Cancel", 0, NULL);
    if (pick >= 0) *out = r[pick].id;
    free(r);
    return pick >= 0;
}

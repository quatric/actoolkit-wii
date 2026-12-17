/* The editors: the Wii counterparts of ACToolkit (Linux)'s gui/ dialogs, as controller-driven screens. */
#include "editors.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "analyzer.h"
#include "convert.h"
#include "data.h"
#include "dlcnet.h"
#include "files.h"
#include "imgload.h"
#include "inspector.h"
#include "items.h"
#include "ui.h"
#include "vff.h"

/* ====================================================================== helpers */

static int g_clip = -1; /* the item copied last, shared by every item list */

static bool ask_u32(const char *title, const char *label, uint32_t *v, uint32_t max)
{
    int64_t x = *v;
    if (!ui_number(title, label, &x, 0, max)) return false;
    *v = (uint32_t)x;
    return true;
}

static const char *item_str(const ac_save_t *s, int code, char *tmp, size_t n)
{
    return ac_item_name(s, code, tmp, n);
}

/* map search: does this item's name (or its hex code) contain q? */
static bool item_matches(const ac_save_t *s, int code, const char *q)
{
    char t[64], hex[8];
    snprintf(hex, sizeof hex, "%04X", code & 0xFFFF);
    const char *name = item_str(s, code, t, sizeof t);
    for (const char *hay[2] = {name, hex}, **h = hay; h < hay + 2; h++)
        for (const char *p = *h; *p; p++) {
            size_t i = 0;
            while (q[i] && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)q[i]))
                i++;
            if (!q[i]) return true;
        }
    return false;
}

/* the next tile after (*cx, *cy), row by row and wrapping, whose item matches q; returns how many tiles match */
static int map_find(const ac_save_t *s, int w, int h, int (*code_at)(const ac_save_t *, int, int, int), int arg,
                    const char *q, int *cx, int *cy)
{
    int n = 0, first = -1, start = *cy * w + *cx;
    for (int k = 1; k <= w * h; k++) {
        int i = (start + k) % (w * h);
        if (item_matches(s, code_at(s, i % w, i / w, arg), q)) {
            n++;
            if (first < 0) first = i;
        }
    }
    if (first >= 0) *cx = first % w, *cy = first / w;
    return n;
}
static int town_code_at(const ac_save_t *s, int x, int y, int arg)
{
    (void)arg;
    return ac_town_item(s, ac_town_tile_index(x, y));
}
static int island_code_at(const ac_save_t *s, int x, int y, int isl)
{
    return ac_island_item(s, isl, (x / 16) * 256 + y * 16 + x % 16);
}

/* HOME asks what to find, - finds the next; a message says how many tiles hold it */
static void map_search(const ac_save_t *s, u32 k, int w, int h, int (*code_at)(const ac_save_t *, int, int, int),
                       int arg, int *cx, int *cy)
{
    static char q[32];
    if (!(k & (UI_HOME | UI_MINUS))) return;
    if (((k & UI_HOME) || !q[0]) && !ui_text("Find an item on the map (name or code)", q, sizeof q - 1)) return;
    if (!q[0]) return;
    int n = map_find(s, w, h, code_at, arg, q, cx, cy);
    if (!n)
        ui_message("Find", "No tile holds that item.");
    else if (k & UI_HOME) {
        char m[96];
        snprintf(m, sizeof m, "%d tile%s match. -: next one.", n, n == 1 ? "" : "s");
        ui_message("Find", m);
    }
}

/* ---- a list of item slots: A pick, 1 empty, 2 copy, + paste, - fill all with the copied item */
typedef struct {
    const ac_save_t *s;
    const uint16_t *v;
    int cols;
} slots_t;

static void slot_row(int i, char *out, size_t n, void *ctx)
{
    slots_t *c = ctx;
    char t[40];
    if (c->cols > 1)
        snprintf(out, n, "%3d (%2d,%2d) %04X %s", i, i % c->cols, i / c->cols, c->v[i],
                 item_str(c->s, c->v[i], t, sizeof t));
    else
        snprintf(out, n, "%3d  %04X %s", i + 1, c->v[i], item_str(c->s, c->v[i], t, sizeof t));
}

/* True when something changed (v is the caller's working copy). */
static bool edit_slots(ac_save_t *s, const char *title, uint16_t *v, int n, int cols)
{
    slots_t c = {s, v, cols};
    int cur = 0;
    bool changed = false;
    for (;;) {
        u32 key;
        int r = ui_list(title, n, slot_row, &c, cur, "A:Pick 1:Empty 2:Copy +:Paste -:Fill",
                        UI_ONE | UI_TWO | UI_PLUS | UI_MINUS, &key);
        if (r < 0) return changed;
        cur = r;
        if (key & UI_ONE)
            v[r] = s->prof.empty_item, changed = true;
        else if (key & UI_TWO)
            g_clip = v[r];
        else if (key & UI_PLUS) {
            if (g_clip >= 0) v[r] = g_clip, changed = true;
        } else if (key & UI_MINUS) {
            if (g_clip >= 0 && ui_confirm("Fill all", "Put the copied item in every slot of this list?"))
                for (int i = 0; i < n; i++)
                    v[i] = g_clip, changed = true;
        } else {
            int code;
            if (pick_item(s, title, v[r], &code)) v[r] = code, changed = true;
        }
    }
}

typedef struct {
    ac_save_t *s;
    int p;
} pctx_t;

typedef struct {
    const char *label;
    void (*show)(pctx_t *, char *, size_t);
    void (*edit)(pctx_t *);
    bool (*avail)(const ac_save_t *);
} field_t;

typedef struct {
    const field_t *f;
    pctx_t *c;
    int n;
    int map[32];
} form_t;

static void form_row(int i, char *out, size_t n, void *ctx)
{
    form_t *fm = ctx;
    const field_t *f = &fm->f[fm->map[i]];
    char val[80] = "";
    if (f->show) f->show(fm->c, val, sizeof val);
    snprintf(out, n, "%-26s %s", f->label, val);
}

static void run_form(const char *title, const field_t *fields, int nf, pctx_t *c)
{
    form_t fm = {fields, c, 0, {0}};
    for (int i = 0; i < nf; i++)
        if (!fields[i].avail || fields[i].avail(c->s)) fm.map[fm.n++] = i;
    int cur = 0;
    for (;;) {
        int r = ui_list(title, fm.n, form_row, &fm, cur, "A: Edit  B: Back", 0, NULL);
        if (r < 0) return;
        cur = r;
        fields[fm.map[r]].edit(c);
    }
}

static bool only_accf(const ac_save_t *s)
{
    return ac_is_accf(s);
}
static bool has_emotions(const ac_save_t *s)
{
    return s->prof.has_emotions;
}

/* ====================================================================== player */

static void sh_name(pctx_t *c, char *o, size_t n)
{
    ac_get_player_name(c->s, c->p, o, n);
}
static void ed_name(pctx_t *c)
{
    char old[64], nw[64];
    ac_get_player_name(c->s, c->p, old, sizeof old);
    snprintf(nw, sizeof nw, "%s", old);
    if (!ui_text("Player name", nw, c->s->prof.p_name_max)) return;
    int n = 0;
    if (ac_is_accf(c->s))
        n = ac_update_player_name(c->s, c->p, nw); /* the other copies of the name in the save, found by the old one */
    ac_write_string(c->s, ac_player_offset(c->s, c->p) + c->s->prof.p_name, nw,
                    c->s->prof.p_name_max); /* the player's own field */
    c->s->modified = true;
    if (n) {
        char m[80];
        snprintf(m, sizeof m, "Name changed (and %d other copies in the save).", n);
        ui_message("Player name", m);
    }
}
static void sh_town(pctx_t *c, char *o, size_t n)
{
    ac_get_town_name(c->s, c->p, o, n);
}
static void ed_townname(pctx_t *c)
{
    char nw[64];
    ac_get_town_name(c->s, c->p, nw, sizeof nw);
    if (!ui_text("Town name", nw, c->s->prof.p_name_max)) return;
    int n = 0;
    if (ac_is_accf(c->s)) n = ac_update_town_name(c->s, c->p, nw); /* the other copies, found by the old name */
    ac_set_town_name(c->s, nw, c->p);                              /* every player's own town name field */
    c->s->modified = true;
    if (n) {
        char m[300], at[160] = "";
        for (int i = ac_rename_extra_from(), k = 0; i < ac_rename_count() && k < 10; i++, k++) {
            size_t l = strlen(at);
            snprintf(at + l, sizeof at - l, "%s%X", k ? " " : "", (unsigned)ac_rename_offset(i));
        }
        snprintf(m, sizeof m, "Town name changed (and %d other copies; %d found by the name alone%s%s).", n,
                 ac_rename_count() - ac_rename_extra_from(), at[0] ? ", at " : "", at);
        ui_message("Town name", m);
    }
}
static void sh_wallet(pctx_t *c, char *o, size_t n)
{
    snprintf(o, n, "%u", (unsigned)ac_get_wallet(c->s, c->p));
}
static void ed_wallet(pctx_t *c)
{
    uint32_t v = ac_get_wallet(c->s, c->p);
    if (ask_u32("Wallet", "Bells on hand", &v, 99999)) ac_set_wallet(c->s, c->p, v);
}
static void sh_bank(pctx_t *c, char *o, size_t n)
{
    snprintf(o, n, "%u", (unsigned)ac_get_bank(c->s, c->p));
}
static void ed_bank(pctx_t *c)
{
    uint32_t v = ac_get_bank(c->s, c->p);
    if (ask_u32("Bank", "Bells in the bank", &v, 999999999)) ac_set_bank(c->s, c->p, v);
}
static void sh_debt(pctx_t *c, char *o, size_t n)
{
    snprintf(o, n, "%u", (unsigned)ac_get_debt(c->s, c->p));
}
static void ed_debt(pctx_t *c)
{
    uint32_t v = ac_get_debt(c->s, c->p);
    if (ask_u32("Debt", "Tom Nook's mortgage", &v, 999999999)) ac_set_debt(c->s, c->p, v);
}
static void sh_pts(pctx_t *c, char *o, size_t n)
{
    snprintf(o, n, "%u", (unsigned)ac_get_nook_points(c->s, c->p, 0));
}
static void ed_pts(pctx_t *c)
{
    uint32_t v = ac_get_nook_points(c->s, c->p, 0);
    if (ask_u32("Nook points", "Bell Points at Nook's point machine", &v, 65535)) ac_set_nook_points(c->s, c->p, 0, v);
}
static void sh_ptsl(pctx_t *c, char *o, size_t n)
{
    snprintf(o, n, "%u", (unsigned)ac_get_nook_points(c->s, c->p, 1));
}
static void ed_ptsl(pctx_t *c)
{
    uint32_t v = ac_get_nook_points(c->s, c->p, 1);
    if (ask_u32("Lifetime Nook points", "Points earned in total (sets Nook's rank)", &v, 65535))
        ac_set_nook_points(c->s, c->p, 1, v);
}
static void sh_ptsm(pctx_t *c, char *o, size_t n)
{
    snprintf(o, n, "%u", (unsigned)ac_get_nook_points(c->s, c->p, 2));
}
static void ed_ptsm(pctx_t *c)
{
    uint32_t v = ac_get_nook_points(c->s, c->p, 2);
    if (ask_u32("Best Nook points", "Highest balance reached", &v, 65535)) ac_set_nook_points(c->s, c->p, 2, v);
}
static void sh_hra(pctx_t *c, char *o, size_t n)
{
    snprintf(o, n, "%u", (unsigned)ac_get_hra_score(c->s, c->p));
}
static void ed_hra(pctx_t *c)
{
    uint32_t v = ac_get_hra_score(c->s, c->p);
    if (ask_u32("HRA score", "Points of the last Happy Room Academy rating", &v, 999999))
        ac_set_hra_score(c->s, c->p, v);
}
static void sh_pbday(pctx_t *c, char *o, size_t n)
{
    int m = 0, d = 0;
    ac_get_player_birthday(c->s, c->p, &m, &d);
    snprintf(o, n, "%d/%d", m, d);
}
static void ed_pbday(pctx_t *c)
{
    int m = 0, d = 0;
    ac_get_player_birthday(c->s, c->p, &m, &d);
    int64_t mo = m ? m : 1, dy = d ? d : 1;
    if (ui_number("Birthday", "Month", &mo, 1, 12) && ui_number("Birthday", "Day", &dy, 1, 31))
        ac_set_player_birthday(c->s, c->p, mo, dy);
}
static bool has_debt(const ac_save_t *s)
{
    return s->prof.p_debt != 0;
}
static bool has_points(const ac_save_t *s)
{
    return s->prof.has_points;
}

static void sh_face(pctx_t *c, char *o, size_t n)
{
    snprintf(o, n, "%d", ac_get_face(c->s, c->p));
}
static void ed_face(pctx_t *c)
{
    int64_t v = ac_get_face(c->s, c->p);
    if (ui_number("Face", ac_is_gc(c->s) ? "Face type" : "Face style (0-15)", &v, 0, ac_is_gc(c->s) ? 255 : 15))
        ac_set_face(c->s, c->p, v);
}
static void sh_hair(pctx_t *c, char *o, size_t n)
{
    snprintf(o, n, "%d", ac_get_hair(c->s, c->p));
}
static void ed_hair(pctx_t *c)
{
    int64_t v = ac_get_hair(c->s, c->p);
    if (ui_number("Hair", "Hair style (0-25)", &v, 0, 25)) ac_set_hair(c->s, c->p, v);
}
static const char *const HAIR_COLORS[] = {"Dark Brown", "Light Brown", "Orange", "Light Blue",
                                          "Gold",       "Light Green", "Pink",   "Black"};
static void sh_hcol(pctx_t *c, char *o, size_t n)
{
    int v = ac_get_hair_color(c->s, c->p);
    if (v >= 0 && v < 8)
        snprintf(o, n, "%d %s", v, HAIR_COLORS[v]);
    else
        snprintf(o, n, "%d", v);
}
static void ed_hcol(pctx_t *c)
{
    int v = ac_get_hair_color(c->s, c->p);
    if (v < 0 || v > 7) v = 0;
    if (ui_choice("Hair color", HAIR_COLORS, 8, &v)) ac_set_hair_color(c->s, c->p, v);
}
static void sh_tan(pctx_t *c, char *o, size_t n)
{
    snprintf(o, n, "%d", ac_get_tan(c->s, c->p));
}
static void ed_tan(pctx_t *c)
{
    int64_t v = ac_get_tan(c->s, c->p);
    if (ui_number("Skin tone", ac_is_gc(c->s) ? "Tan level" : "Tan (0-15; the game shows level value / 2, 0-7)", &v, 0,
                  ac_is_gc(c->s) ? 255 : 15))
        ac_set_tan(c->s, c->p, v);
}
static void sh_shoe(pctx_t *c, char *o, size_t n)
{
    snprintf(o, n, "%d", ac_get_shoe_color(c->s, c->p));
}
static void ed_shoe(pctx_t *c)
{
    int64_t v = ac_get_shoe_color(c->s, c->p);
    if (ui_number("Shoe color", "Shoe color (as Kicks shines it)", &v, 0, 255)) ac_set_shoe_color(c->s, c->p, v);
}

/* the names and order of ACToolkit (Linux)'s emotions editor: stored value + 1, 0 = none */
static const char *const EMOTES[] = {"(none)",      "Happiness", "Laughter",  "Glee",         "Sadness",
                                     "Surprise",    "Outrage",   "Disbelief", "Sleepiness",   "Thought",
                                     "Inspiration", "Agreement", "Distress",  "Bewilderment", "Coldness",
                                     "Shock",       "Passion",   "Delight",   "Bashfulness",  "Resignation",
                                     "Mischief",    "Joy",       "Scheming",  "Anger",        "Worry",
                                     "Sighing",     "Amazement", "Giddiness", "Flourish",     "Shrunk Funk Shuffle",
                                     "Mistaken"};
#define EMOTE_COUNT ((int)(sizeof EMOTES / sizeof EMOTES[0]))
static void sh_emo(pctx_t *c, char *o, size_t n)
{
    int e[4];
    ac_get_emotions(c->s, c->p, e);
    o[0] = 0;
    for (int i = 0; i < 4; i++) {
        size_t l = strlen(o);
        if (e[i] < EMOTE_COUNT)
            snprintf(o + l, n - l, "%s%s", i ? ", " : "", e[i] ? EMOTES[e[i]] : "-");
        else
            snprintf(o + l, n - l, "%s%d", i ? ", " : "", e[i]);
    }
}
static void ed_emo(pctx_t *c)
{
    int e[4];
    ac_get_emotions(c->s, c->p, e);
    bool changed = false;
    for (int i = 0; i < 4; i++) {
        char t[40];
        snprintf(t, sizeof t, "Emotion slot %d", i + 1);
        int v = e[i] < EMOTE_COUNT ? e[i] : 0; /* the list can't start past its end */
        if (!ui_choice(t, EMOTES, EMOTE_COUNT, &v)) return;
        changed |= v != e[i];
        e[i] = v;
    }
    if (changed) ac_set_emotions(c->s, c->p, e);
}

static void ed_pockets(pctx_t *c)
{
    uint16_t v[32];
    int n = ac_get_pockets(c->s, c->p, v);
    if (edit_slots(c->s, "Pockets", v, n, 1)) ac_set_pockets(c->s, c->p, v, n);
}
static void ed_drawers(pctx_t *c)
{
    uint16_t v[160];
    int n = ac_get_drawers(c->s, c->p, v);
    if (edit_slots(c->s, "Drawers", v, n, 5)) ac_set_drawers(c->s, c->p, v, n);
}

static void ed_catalog(pctx_t *c)
{
    ac_save_t *s = c->s;
    if (ac_is_gc(s)) {
        char m[120];
        snprintf(m, sizeof m, "Catalog bits set: %d.\n\nFill the whole catalog (furniture, wallpaper, carpet, paper)?",
                 ac_gc_catalog_total(s, c->p));
        if (ui_confirm("Catalog", m)) ac_fill_gc_catalog(s, c->p);
        if (ui_confirm("Music", "Fill all the K.K. Slider songs too?")) ac_fill_gc_music(s, c->p);
        return;
    }
    static char names[16][48];
    const char *items[16];
    for (int i = 0; i < ac_catalog_range_count; i++) {
        int tot = (ac_catalog_ranges[i].end - ac_catalog_ranges[i].start) / 4 + 1;
        snprintf(names[i], sizeof names[i], "%-10s %3d / %3d", ac_catalog_ranges[i].name,
                 ac_catalog_total(s, c->p, ac_catalog_ranges[i].start, ac_catalog_ranges[i].end), tot);
        items[i] = names[i];
    }
    int n = ac_catalog_range_count;
    snprintf(names[n], sizeof names[n], "Fill the whole catalog");
    items[n] = names[n];
    for (;;) {
        int r = ui_menu("Catalog (A: fill that part)", items, n + 1, 0);
        if (r < 0) return;
        if (r == n) {
            for (int i = 0; i < n; i++)
                ac_fill_catalog(s, c->p, ac_catalog_ranges[i].start, ac_catalog_ranges[i].end);
        } else
            ac_fill_catalog(s, c->p, ac_catalog_ranges[r].start, ac_catalog_ranges[r].end);
        for (int i = 0; i < n; i++) {
            int tot = (ac_catalog_ranges[i].end - ac_catalog_ranges[i].start) / 4 + 1;
            snprintf(names[i], sizeof names[i], "%-10s %3d / %3d", ac_catalog_ranges[i].name,
                     ac_catalog_total(s, c->p, ac_catalog_ranges[i].start, ac_catalog_ranges[i].end), tot);
        }
    }
}

/* ---- patterns: 32x32, a pixel picks one of the 15 colours of the pattern's palette (one of 16 fixed ones) */
static void pattern_rgb(const ac_save_t *s, int p, int slot, uint8_t rgb[16][3])
{
    ac_get_pattern_palette_rgb(s, p, slot, rgb);
}

static void draw_pattern(const uint8_t px[32][32], const uint8_t rgb[16][3], int x0, int y0, int cell)
{
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++) {
            const uint8_t *c = rgb[px[y][x] & 15];
            ui_fill(x0 + x * cell, y0 + y * cell, cell, cell, c[0], c[1], c[2]);
        }
}

static void ed_pattern_edit(ac_save_t *s, int p, int slot)
{
    uint8_t px[32][32], orig[32][32];
    if (!ac_get_pattern_pixels(s, p, slot, px)) return;
    memcpy(orig, px, sizeof px);
    int cx = 0, cy = 0, color = 1;
    uint8_t rgb[16][3];
    pattern_rgb(s, p, slot, rgb);
    const int cell = 11, x0 = 24, y0 = 56, sx = x0 + 32 * cell + 28;
    for (;;) {
        u32 k = ui_begin();
        k |= ui_page("Pattern editor", "A: Paint  B: Save and exit  1: Colour-  2: Colour+");
        draw_pattern(px, rgb, x0, y0, cell);
        for (int i = 0; i <= 32; i += 8) { /* guide lines every 8 pixels */
            ui_fill(x0 + i * cell, y0, 1, 32 * cell, 70, 80, 110);
            ui_fill(x0, y0 + i * cell, 32 * cell, 1, 70, 80, 110);
        }
        int hx, hy;
        bool ptr = ui_pointer(&hx, &hy);
        if (ptr && hx >= x0 && hx < x0 + 32 * cell && hy >= y0 && hy < y0 + 32 * cell) {
            cx = (hx - x0) / cell;
            cy = (hy - y0) / cell;
            if (ui_pointer_down()) px[cy][cx] = color;
        }
        ui_box(x0 + cx * cell - 1, y0 + cy * cell - 1, cell + 2, cell + 2, 255, 40, 40);
        for (int i = 1; i < 16; i++) { /* palette: click a colour (values 1-15; 0 shows as 1) */
            int bx = sx + ((i - 1) % 4) * 42, by = y0 + ((i - 1) / 4) * 42;
            ui_fill(bx, by, 36, 36, rgb[i][0], rgb[i][1], rgb[i][2]);
            ui_box(bx - 1, by - 1, 38, 38, i == color ? 255 : 90, i == color ? 216 : 100, i == color ? 96 : 130);
            if (i == color) ui_box(bx - 2, by - 2, 40, 40, 255, 216, 96);
            if (ui_pointer_in(bx, by, 36, 36) && (k & UI_A)) color = i;
        }
        ui_label(sx, y0 + 4 * 42 + 6, 17, 0xECF0F8FF, "Colour %d", color);
        ui_label(sx, y0 + 4 * 42 + 30, 15, 0x96A2BCFF, "Pixel %d, %d", cx, cy);
        bool done = ui_button(sx, y0 + 4 * 42 + 62, 168, 40, "Save and exit");
        ui_end();
        if (k & UI_UP) cy = (cy + 31) & 31;
        if (k & UI_DOWN) cy = (cy + 1) & 31;
        if (k & UI_LEFT) cx = (cx + 31) & 31;
        if (k & UI_RIGHT) cx = (cx + 1) & 31;
        if (k & (UI_PLUS | UI_TWO)) color = color % 15 + 1;
        if (k & (UI_MINUS | UI_ONE)) color = (color + 13) % 15 + 1;
        if (!ptr && ((k & UI_A) || ((ui_held() & UI_A) && (k & UI_ANY_DIR)))) px[cy][cx] = color;
        if (done || (k & UI_B)) break;
    }
    if (memcmp(orig, px, sizeof px)) ac_set_pattern_pixels(s, p, slot, px); /* only viewing leaves the save untouched */
}

static void pattern_rename(ac_save_t *s, int set, int slot)
{
    char t[64];
    ac_get_pattern_title(s, set, slot, t, sizeof t);
    if (ui_text("Pattern title", t, ac_is_gc(s) && s->prof.pat_title_size ? s->prof.pat_title_size : 16))
        ac_set_pattern_title(s, set, slot, t);
}

static const char *const PALETTE_NAMES[16] = {
    "Palette 1", "Palette 2",  "Palette 3",  "Palette 4",  "Palette 5",  "Palette 6",  "Palette 7",  "Palette 8",
    "Palette 9", "Palette 10", "Palette 11", "Palette 12", "Palette 13", "Palette 14", "Palette 15", "Palette 16"};

/* .pat is PattView's file: the pattern record as the save holds it (0x880 bytes for City Folk) */
static void pattern_export(ac_save_t *s, int set, int slot)
{
    size_t len, off = ac_pattern_block(s, set, slot, &len);
    char dir[200], path[300], t[64], a[40];
    if (!sd_dir(dir, sizeof dir)) {
        ui_message("Export", "No SD card or USB drive is mounted.");
        return;
    }
    ac_get_pattern_title(s, set, slot, t, sizeof t);
    ui_ascii(a, sizeof a, t[0] ? t : "pattern");
    for (char *q = a; *q; q++)
        if (!((*q >= '0' && *q <= '9') || (*q >= 'A' && *q <= 'Z') || (*q >= 'a' && *q <= 'z') || *q == '-')) *q = '_';
    snprintf(path, sizeof path, "%s/%s-%d-%d.pat", dir, a, set, slot);
    char m[360];
    if (ac_in_range(s, off, len) && write_whole(path, s->data + off, len))
        snprintf(m, sizeof m, "Pattern written to\n%s", path);
    else
        snprintf(m, sizeof m, "Couldn't write %s", path);
    ui_message("Export", m);
}

static void pattern_import(ac_save_t *s, int set, int slot)
{
    char path[300];
    size_t len, off = ac_pattern_block(s, set, slot, &len), flen;
    if (!browse_file("Pick a pattern (.pat)", path, sizeof path)) return;
    uint8_t *b = read_whole(path, &flen);
    if (!b) {
        ui_message("Import", "Couldn't read the file.");
        return;
    }
    if (flen != len || !ac_in_range(s, off, len)) {
        char m[120];
        snprintf(m, sizeof m, "A pattern from this game is %u bytes; this file is %u.", (unsigned)len, (unsigned)flen);
        ui_message("Import", m);
    } else {
        memcpy(s->data + off, b, len);
        s->modified = true;
    }
    free(b);
}

/* The official designs Wendell gave out over WiiConnect24, byte for byte as dumped from real saves (creator Wendell
 * under his name in that language, the clothing style no in-game edit can set), so they're the real thing */
static void design_row(int i, char *out, size_t n, void *ctx)
{
    (void)ctx;
    snprintf(out, n, "%-20s %s", official_designs[i].name, official_designs[i].language);
}
static void pattern_official(ac_save_t *s, int set, int slot)
{
    size_t len, off = ac_pattern_block(s, set, slot, &len);
    if (!ac_is_accf(s) || len != 0x880 || !ac_in_range(s, off, len)) {
        ui_message("Official designs", "These are City Folk designs; they can only go into a City Folk pattern slot.");
        return;
    }
    static int cur;
    int r = ui_list("Official design (from Wendell)", official_design_count, design_row, NULL, cur,
                    "A: Put it here  B: Cancel", 0, NULL);
    if (r < 0) return;
    cur = r;
    const uint8_t *d = official_design(r);
    if (!d) {
        ui_message("Official designs", "The built-in designs couldn't be unpacked (out of memory?).");
        return;
    }
    memcpy(s->data + off, d, len);
    s->modified = true;
}

/* A picture (BMP, PNG, JPEG, GIF, TGA or WebP), any size: scaled to 32x32 and matched to the nearest colour of
 * the pattern's palette. img_load gives RGBA with the top row first. */
static void pattern_from_bmp(ac_save_t *s, int set, int slot)
{
    char path[300];
    if (!browse_file("Pick a picture (BMP, PNG, JPEG, GIF, TGA, WebP)", path, sizeof path)) return;
    int w = 0, h = 0;
    uint8_t *img = img_load(path, &w, &h);
    if (!img || w <= 0 || h <= 0) {
        ui_message("Picture",
                   "That isn't a picture this can read. Supported: BMP, PNG, JPEG, GIF, TGA, WebP (up to 4096x4096).");
        free(img);
        return;
    }
    uint8_t rgb[16][3], px[32][32];
    pattern_rgb(s, set, slot, rgb);
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++) {
            int sx = x * w / 32, sy = y * h / 32;
            const uint8_t *q = img + ((size_t)sy * w + sx) * 4; /* RGBA, top row first */
            int best = 1, bd = 1 << 30;
            for (int i = 1; i < 16; i++) { /* values 1-15 are the 15 colours */
                int dr = q[0] - rgb[i][0], dg = q[1] - rgb[i][1], db = q[2] - rgb[i][2],
                    d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
                if (d < bd) bd = d, best = i;
            }
            px[y][x] = best;
        }
    free(img);
    ac_set_pattern_pixels(s, set, slot, px);
}

static void pattern_details(ac_save_t *s, int set, int slot)
{
    char t[64];
    const char *const items[] = {"Title", "Creator", "Creator's town"};
    for (int pick = 0;;) {
        pick = ui_menu("Pattern details", items, ac_is_gc(s) ? 1 : 3, pick);
        if (pick < 0) return;
        if (pick == 0)
            pattern_rename(s, set, slot);
        else if (pick == 1) {
            ac_get_pattern_creator(s, set, slot, t, sizeof t);
            if (ui_text("Creator", t, 8)) ac_set_pattern_creator(s, set, slot, t);
        } else {
            ac_get_pattern_town(s, set, slot, t, sizeof t);
            if (ui_text("Creator's town", t, 8)) ac_set_pattern_town(s, set, slot, t);
        }
    }
}

static void pattern_more(ac_save_t *s, int set, int slot)
{
    const char *const items[] = {"Title, creator and town",
                                 "Palette",
                                 "Export to SD (.pat)",
                                 "Import a .pat",
                                 "Make it from a picture (BMP/PNG/JPEG/GIF/TGA/WebP)",
                                 "Copy to another slot",
                                 "Official design (Wendell)..."};
    int pick = ui_menu("Pattern", items, 7, 0);
    if (pick == 0)
        pattern_details(s, set, slot);
    else if (pick == 1) {
        int v = ac_get_pattern_palette_index(s, set, slot);
        if (ui_choice("Palette", PALETTE_NAMES, 16, &v)) ac_set_pattern_palette_index(s, set, slot, v);
    } else if (pick == 2)
        pattern_export(s, set, slot);
    else if (pick == 3)
        pattern_import(s, set, slot);
    else if (pick == 4)
        pattern_from_bmp(s, set, slot);
    else if (pick == 6)
        pattern_official(s, set, slot);
    else if (pick == 5) {
        int64_t to = slot + 1;
        if (!ui_number("Copy pattern", "Copy over which slot of this set?", &to, 1, ac_pattern_set_count(s, set)))
            return;
        size_t len, src = ac_pattern_block(s, set, slot, &len), dst = ac_pattern_block(s, set, (int)to - 1, &len);
        if (dst != src && ac_in_range(s, src, len) && ac_in_range(s, dst, len))
            memmove(s->data + dst, s->data + src, len), s->modified = true;
    }
}

/* The pattern viewer of the Linux version, with PattView's sets: a page of 8 thumbnails, the chosen one large with
 * its title, creator and palette. +/- change the set (the players, the villagers, the town, house storage). */
static void ed_patterns(pctx_t *c)
{
    ac_save_t *s = c->s;
    int set = c->p, cur = 0, base = -1, lastset = -1;
    static uint8_t px[8][32][32], rgb[8][16][3];
    bool ok[8];
    bool reload = true;
    const int tx = 24, ty = 60, tstep = 76, dx = 196, dy = 60, big = 6, ix = dx + 32 * big + 16;
    for (;;) {
        int count = ac_pattern_set_count(s, set);
        if (cur >= count) cur = count - 1;
        if (cur < 0) cur = 0;
        int page = cur / 8 * 8, shown = count - page < 8 ? count - page : 8;
        if (reload || page != base || set != lastset) {
            for (int i = 0; i < shown; i++) {
                ok[i] = ac_get_pattern_pixels(s, set, page + i, px[i]);
                pattern_rgb(s, set, page + i, rgb[i]);
            }
            reload = false, base = page, lastset = set;
        }
        u32 k = ui_begin();
        char title[96], sn[48];
        snprintf(title, sizeof title, "Patterns - %s", ac_pattern_set_name(s, set, sn, sizeof sn));
        k |= ui_page(title, "A: Draw  1: Rename  2: More  +/-: Set  B: Back");
        for (int i = 0; i < shown; i++) {
            int x = tx + (i % 2) * tstep, y = ty + (i / 2) * tstep;
            if (ok[i])
                draw_pattern((const uint8_t (*)[32])px[i], (const uint8_t (*)[3])rgb[i], x, y, 2);
            else
                ui_fill(x, y, 64, 64, 34, 34, 34);
            bool sel = page + i == cur;
            ui_box(x - 2, y - 2, 68, 68, sel ? 255 : 90, sel ? 216 : 100, sel ? 96 : 130);
            if (sel) ui_box(x - 3, y - 3, 70, 70, 255, 216, 96);
            if (ui_pointer_in(x, y, 64, 64) && (k & UI_A)) {
                cur = page + i;
                k &= ~UI_A;
            }
        }
        if (count > 8) ui_label(tx, ty + 4 * tstep, 15, 0x96A2BCFF, "Page %d / %d", page / 8 + 1, (count + 7) / 8);
        int ci = cur - page;
        ui_fill(dx - 1, dy - 1, 32 * big + 2, 32 * big + 2, 85, 85, 85);
        if (ok[ci]) draw_pattern((const uint8_t (*)[32])px[ci], (const uint8_t (*)[3])rgb[ci], dx, dy, big);
        char t[64], cr[64], a[64];
        ac_get_pattern_title(s, set, cur, t, sizeof t);
        ac_get_pattern_creator(s, set, cur, cr, sizeof cr);
        ui_label(ix, dy, 15, 0x96A2BCFF, "Pattern %d of %d", cur + 1, count);
        ui_ascii(a, sizeof a, t[0] ? t : "(no title)");
        ui_label(ix, dy + 22, 17, 0xECF0F8FF, "%s", a);
        ui_label(ix, dy + 52, 15, 0x96A2BCFF, "Creator");
        if (!ac_is_gc(s)) {
            char tw[64];
            ac_get_pattern_town(s, set, cur, tw, sizeof tw);
            char line[140];
            snprintf(line, sizeof line, "%s%s%s", cr[0] ? cr : "-", tw[0] ? " of " : "", tw);
            ui_ascii(a, sizeof a, line);
        } else
            ui_ascii(a, sizeof a, cr[0] ? cr : "-");
        ui_label(ix, dy + 72, 17, 0xECF0F8FF, "%s", a);
        ui_label(ix, dy + 102, 15, 0x96A2BCFF, "Palette %d", ac_get_pattern_palette_index(s, set, cur) + 1);
        for (int i = 1; i < 16; i++) {
            int bx = ix + ((i - 1) % 8) * 24, by = dy + 124 + ((i - 1) / 8) * 24;
            ui_fill(bx, by, 20, 20, rgb[ci][i][0], rgb[ci][i][1], rgb[ci][i][2]);
            ui_box(bx - 1, by - 1, 22, 22, 136, 136, 136);
        }
        bool draw = ui_button(dx, dy + 32 * big + 14, 120, 36, "Draw");
        bool ren = ui_button(dx + 132, dy + 32 * big + 14, 120, 36, "Rename");
        bool more = ui_button(dx + 264, dy + 32 * big + 14, 120, 36, "More...");
        ui_end();
        if (k & UI_UP) cur = cur - 2 < 0 ? cur : cur - 2;
        if (k & UI_DOWN) cur = cur + 2 >= count ? cur : cur + 2;
        if (k & UI_LEFT) cur = cur > 0 ? cur - 1 : count - 1;
        if (k & UI_RIGHT) cur = cur + 1 < count ? cur + 1 : 0;
        int sets = ac_pattern_sets(s);
        if (k & UI_PLUS) set = (set + 1) % sets, cur = 0;
        if (k & UI_MINUS) set = (set + sets - 1) % sets, cur = 0;
        if (k & UI_B) return;
        if (ren || (k & UI_ONE)) {
            pattern_rename(s, set, cur);
            reload = true;
        } else if (more || (k & UI_TWO)) {
            pattern_more(s, set, cur);
            reload = true;
        } else if (draw || ((k & UI_A) && !ui_pointer(NULL, NULL))) {
            ed_pattern_edit(s, set, cur);
            reload = true;
        }
    }
}

static void letter_row(int i, char *out, size_t n, void *ctx)
{
    pctx_t *c = ctx;
    char snd[64], t[40];
    ac_get_letter_sender(c->s, c->p, i, snd, sizeof snd);
    if (ac_letter_empty(c->s, c->p, i))
        snprintf(out, n, "%d  (empty)", i + 1);
    else
        snprintf(out, n, "%d  from %-16.16s  %s", i + 1, snd,
                 ac_get_letter_item(c->s, c->p, i) == 0xFFF1
                     ? ""
                     : item_str(c->s, ac_get_letter_item(c->s, c->p, i), t, sizeof t));
}
static void ed_letters(pctx_t *c)
{
    int cur = 0;
    for (;;) {
        int r = ui_list("Mail (read only)", 10, letter_row, c, cur, "A: Read  B: Back", 0, NULL);
        if (r < 0) return;
        cur = r;
        if (ac_letter_empty(c->s, c->p, r)) continue;
        char h[160], b[512], m[800];
        ac_get_letter_header(c->s, c->p, r, h, sizeof h);
        ac_get_letter_body(c->s, c->p, r, b, sizeof b);
        snprintf(m, sizeof m, "%s\n\n%s", h, b);
        ui_message("Letter", m);
    }
}

/* ---- flags: the town's 64 and a player's four banks, named where the decomp names them ---- */
typedef struct {
    ac_save_t *s;
    int p, bank;
} flagctx_t; /* p < 0: the town */
static const char *flag_label(const flagctx_t *f, int bit)
{
    for (const ac_flag_name_t *n = f->p < 0 ? AC_TOWN_FLAG_NAMES : AC_PLAYER_FLAG_NAMES[f->bank]; n->bit >= 0; n++)
        if (n->bit == bit) return n->name;
    return NULL;
}
static bool flag_on(const flagctx_t *f, int bit)
{
    return f->p < 0 ? ac_get_town_flag(f->s, bit) : ac_get_player_flag(f->s, f->p, f->bank, bit);
}
static void flag_row(int i, char *out, size_t n, void *ctx)
{
    const flagctx_t *f = ctx;
    const char *nm = flag_label(f, i);
    snprintf(out, n, "%3d  [%c]  %s", i, flag_on(f, i) ? 'x' : ' ', nm ? nm : "(not named)");
}
static void ed_flag_list(ac_save_t *s, int p, int bank, const char *title)
{
    flagctx_t f = {s, p, bank};
    int cur = 0, count = p < 0 ? AC_TOWN_FLAGS : ac_player_flag_count(bank);
    for (;;) {
        int r = ui_list(title, count, flag_row, &f, cur, "A: Toggle  B: Back", 0, NULL);
        if (r < 0) return;
        cur = r;
        if (p < 0)
            ac_set_town_flag(s, r, !flag_on(&f, r));
        else
            ac_set_player_flag(s, p, bank, r, !flag_on(&f, r));
    }
}
static void ed_pflags(pctx_t *c)
{
    static const char *const banks[] = {"Bank 0: 160 flags", "Bank 1: 128 flags (daily)", "Bank 2: 128 flags",
                                        "Bank 3: 128 flags"};
    int cur = 0;
    for (;;) {
        cur = ui_menu("Player flags", banks, 4, cur);
        if (cur < 0) return;
        char t[48];
        snprintf(t, sizeof t, "Player %d flags, bank %d", c->p + 1, cur);
        ed_flag_list(c->s, c->p, cur, t);
    }
}
static void ed_tflags(pctx_t *c)
{
    ed_flag_list(c->s, -1, 0, "Town flags");
}

static void ed_encyc(pctx_t *c)
{
    if (ui_confirm("Encyclopedia", "Mark every fish and insect as caught for this player?"))
        ac_fill_encyclopedia(c->s, c->p);
}

static const field_t PLAYER_FIELDS[] = {
    {"Name", sh_name, ed_name, NULL},
    {"Town name", sh_town, ed_townname, NULL},
    {"Wallet", sh_wallet, ed_wallet, NULL},
    {"Bank", sh_bank, ed_bank, NULL},
    {"Debt (mortgage)", sh_debt, ed_debt, has_debt},
    {"Nook points", sh_pts, ed_pts, has_points},
    {"Nook points (lifetime)", sh_ptsl, ed_ptsl, has_points},
    {"Nook points (best)", sh_ptsm, ed_ptsm, has_points},
    {"HRA score (last rating)", sh_hra, ed_hra, only_accf},
    {"Birthday", sh_pbday, ed_pbday, only_accf},
    {"Face", sh_face, ed_face, NULL},
    {"Hair style", sh_hair, ed_hair, only_accf},
    {"Hair color", sh_hcol, ed_hcol, only_accf},
    {"Skin tone", sh_tan, ed_tan, NULL},
    {"Shoe color", sh_shoe, ed_shoe, only_accf},
    {"Emotions", sh_emo, ed_emo, has_emotions},
    {"Pockets", NULL, ed_pockets, NULL},
    {"Drawers", NULL, ed_drawers, only_accf},
    {"Catalog / music", NULL, ed_catalog, NULL},
    {"Patterns", NULL, ed_patterns, NULL},
    {"Mail", NULL, ed_letters, only_accf},
    {"Encyclopedia", NULL, ed_encyc, only_accf},
    {"Flags (4 banks)", NULL, ed_pflags, only_accf},
};
static void player_row(int i, char *out, size_t n, void *ctx)
{
    ac_save_t *s = ctx;
    char nm[64];
    ac_get_player_name(s, i, nm, sizeof nm);
    snprintf(out, n, "Player %d: %s", i + 1, ac_player_exists(s, i) ? nm : "(no player)");
}

void ed_player(ac_save_t *s)
{
    int cur = 0;
    for (;;) {
        int r = ui_list("Players", s->prof.player_count, player_row, s, cur, "A: Edit  B: Back", 0, NULL);
        if (r < 0) return;
        cur = r;
        if (!ac_player_exists(s, r) && !ui_confirm("Empty slot", "There's no player in this slot. Edit it anyway?"))
            continue;
        pctx_t c = {s, r};
        char t[64];
        snprintf(t, sizeof t, "Player %d", r + 1);
        run_form(t, PLAYER_FIELDS, sizeof PLAYER_FIELDS / sizeof PLAYER_FIELDS[0], &c);
    }
}

/* ====================================================================== town */

static const char *const NOOK_ACCF[] = {"Nook's Cranny", "Nook 'n' Go", "Nookway", "Nookington's"};
static const char *const GRASS[] = {"Style 1", "Style 2", "Style 3"}; /* the grass shape, as the Linux menu names it */
static const char *const GATES[] = {"Stone", "Wood", "Brick"};

static bool has_island(const ac_save_t *s)
{
    return s->prof.has_island;
}
static void sh_nook(pctx_t *c, char *o, size_t n)
{
    int v = ac_get_nook_style(c->s);
    snprintf(o, n, "%d %s", v, v < 4 ? NOOK_ACCF[v] : "");
}
static void ed_nook(pctx_t *c)
{
    int v = ac_get_nook_style(c->s);
    if (v < 0 || v > 3) v = 0;
    if (ui_choice("Nook's store", NOOK_ACCF, 4, &v)) ac_set_nook_style(c->s, v);
}
static void sh_grass(pctx_t *c, char *o, size_t n)
{
    int v = ac_get_grass_style(c->s);
    snprintf(o, n, "%s", v >= 0 && v < 3 ? GRASS[v] : "?");
}
static void ed_grass(pctx_t *c)
{
    int v = ac_get_grass_style(c->s);
    if (v < 0 || v > 2) v = 0;
    if (ui_choice("Grass style", GRASS, 3, &v)) ac_set_grass_style(c->s, v);
}
static void sh_gate(pctx_t *c, char *o, size_t n)
{
    int v = ac_get_gate_style(c->s);
    snprintf(o, n, "%s", v >= 0 && v < 3 ? GATES[v] : "?");
}
static void ed_gate(pctx_t *c)
{
    int v = ac_get_gate_style(c->s);
    if (v < 0 || v > 2) v = 0;
    if (ui_choice("Gate style", GATES, 3, &v)) ac_set_gate_style(c->s, v);
}
static void sh_don(pctx_t *c, char *o, size_t n)
{
    snprintf(o, n, "%u", (unsigned)ac_get_donation(c->s));
}
static void ed_don(pctx_t *c)
{
    uint32_t v = ac_get_donation(c->s);
    if (ask_u32("Donations", "Bells donated to the town", &v, 0xFFFFFFFF)) ac_set_donation(c->s, v);
}
static void ed_soldout(pctx_t *c)
{
    ac_clear_sold_out_flags(c->s);
    ui_message("Nook's store", "Sold-out flags cleared.");
}

/* ---- acres, buildings, signs */
static void acre_row(int i, char *out, size_t n, void *ctx)
{
    ac_save_t *s = ctx;
    char t[48];
    int a = ac_acre(s, i);
    snprintf(out, n, "Acre (%d,%d)   0x%04X %s", i % s->prof.acre_x_count, i / s->prof.acre_x_count, a,
             ac_is_accf(s) ? item_str(s, a, t, sizeof t) : "");
}

/* City Folk acres by name, as the Linux acre editor lists them (the "acres" category of the item list) */
typedef struct {
    int idx[1024];
    int n;
} acres_t;
static void acre_pick_row(int i, char *out, size_t n, void *ctx)
{
    acres_t *a = ctx;
    snprintf(out, n, "0x%04X %s", accf_items[a->idx[i]].code, accf_items[a->idx[i]].name);
}
static bool pick_acre(uint32_t *v)
{
    static acres_t a;
    if (!a.n)
        for (int i = 0; i < accf_item_count && a.n < 1024; i++)
            if (!strcmp(accf_category_names[accf_items[i].cat], "acres") && accf_items[i].code) a.idx[a.n++] = i;
    int start = 0;
    for (int i = 0; i < a.n; i++)
        if (accf_items[a.idx[i]].code == *v) start = i;
    u32 key;
    int r = ui_list("Acre", a.n, acre_pick_row, &a, start, "A: Choose  2: Code  B: Cancel", UI_TWO, &key);
    if (r < 0) return false;
    if (key & UI_TWO) return ui_hex("Acre", "Acre ID", v, 4);
    *v = accf_items[a.idx[r]].code;
    return true;
}
static void ed_acres(pctx_t *c)
{
    int cur = 0;
    for (;;) {
        u32 key;
        int r = ui_list("Acres", c->s->prof.acre_count, acre_row, c->s, cur,
                        "A: Edit code  1: Export  2: Import  B: Back", UI_ONE | UI_TWO, &key);
        if (key & (UI_ONE | UI_TWO)) { /* ACToolkit 1.3's acre layout: the acre words as the save holds them */
            size_t n = (size_t)c->s->prof.acre_count * 2, off = ac_soff(c->s, c->s->prof.acre_data_offset), len;
            char dir[200], path[300], m[360];
            if (!ac_in_range(c->s, off, n)) continue;
            if (key & UI_ONE) {
                if (!sd_dir(dir, sizeof dir)) {
                    ui_message("Acres", "No SD card or USB drive is mounted.");
                    continue;
                }
                snprintf(path, sizeof path, "%s/acre-layout.bin", dir);
                snprintf(m, sizeof m, write_whole(path, c->s->data + off, n) ? "Written to\n%s" : "Couldn't write %s",
                         path);
                ui_message("Acres", m);
            } else if (browse_file("Pick an acre layout (.bin)", path, sizeof path)) {
                uint8_t *b = read_whole(path, &len);
                if (b && len == n)
                    memcpy(c->s->data + off, b, n), c->s->modified = true;
                else
                    ui_message("Acres", "That acre layout is for another game (wrong size).");
                free(b);
            }
            continue;
        }
        if (r < 0) return;
        cur = r;
        uint32_t v = ac_acre(c->s, r);
        if (ac_is_accf(c->s) ? pick_acre(&v) : ui_hex("Acre", "Acre ID", &v, 4)) ac_set_acre(c->s, r, v);
    }
}

/* coordinates are stored as map tile + 0x10, (0, 0) meaning none: shown and edited as map tiles like the Linux editor
 */
#define BLD_OFF 0x10
typedef struct {
    ac_save_t *s;
    bool signs;
} bld_t;
static void bld_get(const bld_t *b, int i, int *x, int *y)
{
    if (b->signs)
        ac_get_sign(b->s, i, x, y);
    else
        ac_get_building(b->s, i, x, y);
}
static void bld_row(int i, char *out, size_t n, void *ctx)
{
    bld_t *b = ctx;
    int x, y;
    char nm[32];
    bld_get(b, i, &x, &y);
    if (b->signs)
        snprintf(nm, sizeof nm, "Sign %d", i);
    else
        snprintf(nm, sizeof nm, "%s", ac_building_names[i]);
    if (x || y)
        snprintf(out, n, "%-24s (%2d,%2d)", nm, x >= BLD_OFF ? x - BLD_OFF : 0, y >= BLD_OFF ? y - BLD_OFF : 0);
    else
        snprintf(out, n, "%-24s  none", nm);
}
static void ed_buildings_common(pctx_t *c, bool signs)
{
    bld_t b = {c->s, signs};
    int cur = 0;
    for (;;) {
        u32 key;
        int r = ui_list(signs ? "Signs" : "Buildings", signs ? AC_SIGN_COUNT : AC_BUILDING_COUNT, bld_row, &b, cur,
                        "A: Move  1: Remove  B: Back", UI_ONE, &key);
        if (r < 0) return;
        cur = r;
        int x, y;
        if (key & UI_ONE)
            x = y = 0;
        else {
            bld_get(&b, r, &x, &y);
            int64_t nx = x >= BLD_OFF ? x - BLD_OFF : 0, ny = y >= BLD_OFF ? y - BLD_OFF : 0;
            if (!ui_number("X position", "Map tile X (0-79)", &nx, 0, 79)) continue;
            if (!ui_number("Y position", "Map tile Y (0-79)", &ny, 0, 79)) continue;
            x = nx + BLD_OFF, y = ny + BLD_OFF;
        }
        if (signs)
            ac_set_sign(c->s, r, x, y);
        else
            ac_set_building(c->s, r, x, y);
    }
}
static void ed_buildings(pctx_t *c)
{
    ed_buildings_common(c, false);
}
static void ed_signs(pctx_t *c)
{
    ed_buildings_common(c, true);
}

/* ---- the town map: colours by kind of item, drawn straight into the framebuffer */
typedef struct {
    uint8_t r, g, b;
} rgb_t;

static rgb_t accf_color(int code)
{
    if (code == 0xFFF1) return (rgb_t){255, 255, 255};
    if (code >= 0x0001 && code <= 0x0056) return (rgb_t){0, 255, 0};
    if ((code >= 0x0057 && code <= 0x005A) || (code >= 0x00DE && code <= 0x00E1)) return (rgb_t){206, 134, 0};
    if (code >= 0x005B && code <= 0x0073) return (rgb_t){0, 0, 0};
    if (code >= 0x0074 && code <= 0x0093) return (rgb_t){255, 221, 170};
    if (code >= 0x009E && code <= 0x00BD) return (rgb_t){255, 51, 153};
    if (code >= 0x00BE && code <= 0x00DD) return (rgb_t){153, 102, 204};
    if ((code >= 0x9000 && code <= 0xB2E4) || (code >= 0xCE80 && code <= 0xCF54)) return (rgb_t){255, 255, 0};
    if (code >= 0xB2E5 && code <= 0xCE50) return (rgb_t){0, 255, 255};
    return (rgb_t){128, 5, 23};
}

static rgb_t gc_color(int code)
{
    if (code == 0) return (rgb_t){76, 196, 80};
    if (code == 0xFFFF) return (rgb_t){100, 180, 240};
    if (code == 0xFF00) return (rgb_t){80, 150, 220};
    if (code <= 0x0003) return (rgb_t){76, 196, 80};
    if (code <= 0x001F) return (rgb_t){20, 120, 20};
    if (code <= 0x005D) return (rgb_t){120, 100, 70};
    if (code <= 0x0067) return (rgb_t){60, 160, 50};
    if (code <= 0x0077) return (rgb_t){255, 105, 180};
    if (code <= 0x0084) return (rgb_t){80, 80, 80};
    if (code <= 0x009F) return (rgb_t){120, 100, 70};
    if (code <= 0x07FF) return (rgb_t){76, 196, 80};
    if (code <= 0x0FFF) return (rgb_t){140, 115, 70};
    if (code <= 0x1FFF) return (rgb_t){60, 140, 130};
    if (code <= 0x2FFF) return (rgb_t){160, 140, 50};
    if (code <= 0x3FFF) return (rgb_t){60, 140, 130};
    if (code <= 0x9FFF) return (rgb_t){140, 115, 70};
    if (code <= 0xFEFF) return (rgb_t){50, 50, 50};
    return (rgb_t){100, 180, 240};
}

/* both games store the map acre after acre (16x16 tiles, 5 acres a row); ACCF grass has its own order */
static int tile_index(const ac_save_t *s, int x, int y)
{
    (void)s;
    return ac_town_tile_index(x, y);
}

enum { LAYER_ITEMS, LAYER_GRASS, LAYER_BURIED, LAYERS };

static void tile_draw(const ac_save_t *s, int x, int y, int layer, int ox, int oy, int cell)
{
    int idx = tile_index(s, x, y), px = ox + x * cell, py = oy + y * cell;
    rgb_t c;
    if (layer == LAYER_GRASS && !ac_is_gc(s)) {
        int g =
            ac_get_grass(s, ac_grass_index(x, y)); /* 0 dead (brown) .. 255 full (green), as the Linux grass editor */
        c = (rgb_t){150 - g * 110 / 255, 100 + g * 100 / 255, 40};
    } else if (layer == LAYER_BURIED && !ac_is_gc(s)) {
        int acre = ac_is_accf(s) ? (y / 16) * 5 + x / 16 : 0;
        c = ac_is_buried(s, x, y % 16, acre) ? (rgb_t){255, 140, 0} : (rgb_t){40, 40, 40};
    } else {
        int code = ac_town_item(s, idx);
        c = ac_is_gc(s) ? gc_color(code) : accf_color(code);
    }
    ui_fill(px, py, cell, cell, c.r, c.g, c.b);
}

/* City Folk: only plain tiles (empty, trees, weeds, rocks, patterns, flowers, items, furniture) may be painted over or
 * painted; buildings, water, cliffs and other special codes are left alone because the game crashes without them. */
static bool accf_plain(uint32_t c)
{
    return c == 0xFFF1 || (c >= 0x0001 && c <= 0x00E1 && !(c >= 0x0094 && c <= 0x009D)) ||
           (c >= 0x9000 && c <= 0xB2E4) || (c >= 0xB2E5 && c <= 0xCE50) || (c >= 0xCE80 && c <= 0xCF54);
}
static bool paint_ok(const ac_save_t *s, int idx, uint32_t brush)
{
    return ac_is_gc(s) || (accf_plain(ac_town_item(s, idx)) && accf_plain(brush));
}

static void ed_towntasks(pctx_t *c); /* remove weeds / trees / rocks / flowers etc. across the whole map */

static void ed_townmap(pctx_t *c)
{
    ac_save_t *s = c->s;
    const int W = 80, H = ac_is_accf(s) ? 80 : 96, cell = ac_is_accf(s) ? 5 : 4, ox = 12, oy = 42;
    const int rx = ox + W * cell + 16, rw = ui_screen_w() - rx - 12;
    int cx = 0, cy = 0, layer = LAYER_ITEMS;
    int brush = s->prof.empty_item, grass = 255;
    static const char *const LN[] = {"Items", "Grass wear", "Buried"};
    for (;;) {
        u32 k = ui_begin();
        k |= ui_page("Town map", "A: Paint  2: Grab  +: Brush  1: Layer  HOME: Find  -: Next  B: Back");
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                tile_draw(s, x, y, layer, ox, oy, cell);
        for (int a = 0; a <= W; a += 16)
            ui_fill(ox + a * cell, oy, 1, H * cell, 90, 90, 110); /* acre borders */
        for (int a = 0; a <= H; a += 16)
            ui_fill(ox, oy + a * cell, W * cell, 1, 90, 90, 110);
        int hx, hy;
        bool ptr = ui_pointer(&hx, &hy),
             onmap = ptr && hx >= ox && hx < ox + W * cell && hy >= oy && hy < oy + H * cell;
        if (onmap) {
            cx = (hx - ox) / cell;
            cy = (hy - oy) / cell;
        }
        ui_box(ox + cx * cell - 1, oy + cy * cell - 1, cell + 2, cell + 2, 255, 40, 40);
        char t[48];
        int code = ac_town_item(s, tile_index(s, cx, cy));
        ui_label(rx, 52, 17, 0xFFD860FF, "(%d, %d)", cx, cy);
        ui_label(rx, 76, 15, 0x96A2BCFF, "%s layer", LN[layer]);
        ui_label(rx, 100, 15, 0xECF0F8FF, "%04X", code);
        ui_label(rx, 118, 15, 0xECF0F8FF, "%.24s", item_str(s, code, t, sizeof t));
        bool gl = layer == LAYER_GRASS && !ac_is_gc(s);
        if (gl) {
            ui_label(rx, 118, 15, 0xECF0F8FF, "Grass %d", ac_get_grass(s, ac_grass_index(cx, cy)));
            ui_label(rx, 150, 15, 0x96A2BCFF, "Brush: grass %d", grass);
        } else {
            ui_label(rx, 150, 15, 0x96A2BCFF, "Brush %04X", brush);
            ui_label(rx, 168, 15, 0xECF0F8FF, "%.24s", item_str(s, brush, t, sizeof t));
        }
        if (layer == LAYER_BURIED && !ac_is_gc(s)) ui_label(rx, 196, 14, 0x96A2BCFF, "A toggles buried");
        bool bl = !ac_is_gc(s) && ui_button(rx, 224, rw, 34, "Next layer");
        bool bb = ui_button(rx, 266, rw, 34, gl ? "Grass value..." : "Pick brush...");
        bool bg = ui_button(rx, 308, rw, 34, gl ? "Grab value" : "Grab item");
        bool bf = gl && ui_button(rx, 350, rw, 34, "All tiles...");
        bool btsk = !gl && !ac_is_gc(s) && ui_button(rx, 350, rw, 34, "Remove weeds, trees...");
        bool bk = ui_button(rx, (gl || !ac_is_gc(s)) ? 392 : 366, rw, 34, "Back");
        ui_end();
        bool a_press = (k & UI_A) && (!ptr || onmap);
        bool a = a_press || (ui_pointer_down() && onmap) || ((ui_held() & UI_A) && (k & UI_ANY_DIR));
        if (k & UI_UP) cy = cy > 0 ? cy - 1 : cy;
        if (k & UI_DOWN) cy = cy < H - 1 ? cy + 1 : cy;
        if (k & UI_LEFT) cx = cx > 0 ? cx - 1 : cx;
        if (k & UI_RIGHT) cx = cx < W - 1 ? cx + 1 : cx;
        if (bk || (k & UI_B)) return;
        map_search(s, k, W, H, town_code_at, 0, &cx, &cy);
        if ((k & UI_ONE) || bl) {
            layer = (layer + 1) % LAYERS;
            if (ac_is_gc(s)) layer = LAYER_ITEMS;
        }
        if ((k & UI_TWO) || bg) {
            if (gl)
                grass = ac_get_grass(s, ac_grass_index(cx, cy));
            else
                brush = ac_town_item(s, tile_index(s, cx, cy));
        }
        if ((k & UI_PLUS) || bb) {
            int it;
            int64_t g = grass;
            if (gl) {
                if (ui_number("Grass", "Grass health (0 dead, 255 full)", &g, 0, 255)) grass = g;
            } else if (pick_item(s, "Brush item", brush, &it))
                brush = it;
        }
        if (bf) {
            static const char *const ALL[] = {"Restore all (255)", "Remove all (0)"};
            int r = ui_menu("All grass tiles", ALL, 2, 0);
            if (r >= 0)
                for (int i = 0; i < s->prof.grass_data_size; i++)
                    ac_set_grass(s, i, r ? 0 : 255);
        }
        if (btsk) ed_towntasks(c); /* bulk remove weeds / trees / rocks / flowers / patterns / items */
        if (a && gl)
            ac_set_grass(s, ac_grass_index(cx, cy), grass);
        else if (a && layer == LAYER_BURIED && !ac_is_gc(s)) {
            if (a_press) ac_toggle_buried(s, cx, cy % 16, ac_is_accf(s) ? (cy / 16) * 5 + cx / 16 : 0);
        } else if (a && layer == LAYER_ITEMS) {
            int ti = tile_index(s, cx, cy);
            if (paint_ok(s, ti, brush)) ac_set_town_item(s, ti, brush);
        }
    }
}

/* ACToolkit 1.3's town editor tasks and its town layout file */
static void ed_towntasks(pctx_t *c)
{
    static const char *const T[] = {"Remove all items",      "Remove trees",         "Remove flowers",
                                    "Remove rocks",          "Remove patterns",      "Remove weeds",
                                    "Revive wilted flowers", "Replenish fruit trees"};
    for (int pick = 0;;) {
        pick = ui_menu("Town tasks", T, TASK_COUNT, pick);
        if (pick < 0) return;
        char m[96];
        snprintf(m, sizeof m, "%s on the whole town map?", T[pick]);
        if (!ui_confirm("Town tasks", m)) continue;
        snprintf(m, sizeof m, "%d tiles changed.", ac_town_task(c->s, pick));
        ui_message("Town tasks", m);
    }
}

static void ed_townlayout(pctx_t *c)
{
    static const char *const M[] = {"Export the town layout to SD", "Import a town layout (.bin)"};
    int r = ui_menu("Town layout (ACToolkit 1.3 .bin)", M, 2, 0);
    char dir[200], path[300], m[360];
    if (r == 0) {
        uint8_t *b = malloc(AC_TOWN_LAYOUT_SIZE);
        if (!b) return;
        if (!sd_dir(dir, sizeof dir))
            ui_message("Town layout", "No SD card or USB drive is mounted.");
        else {
            snprintf(path, sizeof path, "%s/town-layout.bin", dir);
            ac_export_town_layout(c->s, b);
            snprintf(m, sizeof m, write_whole(path, b, AC_TOWN_LAYOUT_SIZE) ? "Written to\n%s" : "Couldn't write %s",
                     path);
            ui_message("Town layout", m);
        }
        free(b);
    } else if (r == 1) {
        size_t n;
        if (!browse_file("Pick a town layout (.bin)", path, sizeof path)) return;
        uint8_t *b = read_whole(path, &n);
        if (!b || n != AC_TOWN_LAYOUT_SIZE)
            ui_message("Town layout", "That isn't a town layout file (20270 bytes).");
        else if (ui_confirm("Town layout",
                            "Replace the map, grass, buried spots, buildings and signs with this layout?"))
            ac_import_town_layout(c->s, b);
        free(b);
    }
}

static const char *const FRUIT_GC[] = {"Apple", "Cherry", "Pear", "Peach", "Orange"};
static const char *const FRUIT_CF[] = {"Apple", "Orange", "Pear", "Peach", "Cherry"};
static const char *const WEATHER[] = {"None", "Rain", "Snow", "Cherry blossoms", "Fall leaves"};
static const char *const STATIONS[] = {"Station 1",  "Station 2",  "Station 3",  "Station 4",  "Station 5",
                                       "Station 6",  "Station 7",  "Station 8",  "Station 9",  "Station 10",
                                       "Station 11", "Station 12", "Station 13", "Station 14", "Station 15"};
static void sh_fruit(pctx_t *c, char *o, size_t n)
{
    int v = ac_get_native_fruit(c->s);
    if (v >= 0 && v < 5)
        snprintf(o, n, "%s", (ac_is_gc(c->s) ? FRUIT_GC : FRUIT_CF)[v]);
    else
        snprintf(o, n, "(%d)", v);
}
static void ed_fruit(pctx_t *c)
{
    int v = ac_get_native_fruit(c->s);
    if (ui_choice("Native fruit", ac_is_gc(c->s) ? FRUIT_GC : FRUIT_CF, 5, &v)) ac_set_native_fruit(c->s, v);
}
static void sh_weather(pctx_t *c, char *o, size_t n)
{
    int v = ac_get_weather(c->s);
    snprintf(o, n, "%s", v >= 0 && v <= 4 ? WEATHER[v] : "?");
}
static void ed_weather(pctx_t *c)
{
    int v = ac_get_weather(c->s);
    if (v < 0 || v > 4) v = 0;
    if (ui_choice("Weather", WEATHER, 5, &v)) ac_set_weather(c->s, v);
}
static void sh_station(pctx_t *c, char *o, size_t n)
{
    snprintf(o, n, "%d", ac_get_train_station(c->s) + 1);
}
static void ed_station(pctx_t *c)
{
    int v = ac_get_train_station(c->s);
    if (v < 0 || v > 14) v = 0;
    if (ui_choice("Train station", STATIONS, 15, &v)) ac_set_train_station(c->s, v);
}

static void sh_shoplevel(pctx_t *c, char *o, size_t n)
{
    snprintf(o, n, "%d", ac_get_nook_style(c->s));
}
static void ed_shoplevel(pctx_t *c)
{
    int64_t v = ac_get_nook_style(c->s);
    if (ui_number("Shop level", "Nook's shop level (0-3)", &v, 0, 3)) ac_set_nook_style(c->s, v);
}
static bool only_gc(const ac_save_t *s)
{
    return ac_is_gc(s);
}
static void sh_perfect(pctx_t *c, char *o, size_t n)
{
    int v = ac_get_perfect_days(c->s);
    if (v < 0)
        snprintf(o, n, "not perfect");
    else
        snprintf(o, n, "%d", v);
}
static void ed_perfect(pctx_t *c)
{
    int64_t v = ac_get_perfect_days(c->s);
    if (ui_number("Perfect town", "Days the town has been perfect (-1: not perfect)", &v, -1, 127))
        ac_set_perfect_days(c->s, (int)v);
}
static const char *const VISITORS[10] = {"Not decided", "Town event", "Joan",    "K.K. Slider", "Nobody",
                                         "Wisp",        "UFO",        "Wendell", "Pascal",      "Saharah"};
static const char *const WDAYS[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static void sh_visitor(pctx_t *c, int d, char *o, size_t n)
{
    int v = ac_get_visitor(c->s, d);
    snprintf(o, n, "%s", v >= 0 && v < 10 ? VISITORS[v] : "?");
}
static void ed_visitor(pctx_t *c, int d)
{
    int v = ac_get_visitor(c->s, d);
    if (ui_choice(WDAYS[d], VISITORS, 10, &v)) ac_set_visitor(c->s, d, v);
}
#define VISITOR_ROW(n)                                                                                                 \
    static void sh_vis##n(pctx_t *c, char *o, size_t l)                                                                \
    {                                                                                                                  \
        sh_visitor(c, n, o, l);                                                                                        \
    }                                                                                                                  \
    static void ed_vis##n(pctx_t *c)                                                                                   \
    {                                                                                                                  \
        ed_visitor(c, n);                                                                                              \
    }
VISITOR_ROW(0)
VISITOR_ROW(1)
VISITOR_ROW(2)
VISITOR_ROW(3) VISITOR_ROW(4) VISITOR_ROW(5) VISITOR_ROW(6) static void sh_clock(pctx_t *c, char *o, size_t n)
{
    snprintf(o, n, "%+lld s (%+.1f days)", (long long)ac_get_clock_offset(c->s), ac_get_clock_offset(c->s) / 86400.0);
}
static void ed_clock(pctx_t *c)
{
    int64_t v = ac_get_clock_offset(c->s);
    if (ui_number("Clock offset", "Seconds the game clock is ahead of the console", &v, -315360000, 315360000))
        ac_set_clock_offset(c->s, v);
}
static void sh_mtree(pctx_t *c, char *o, size_t n)
{
    int k = 0;
    for (int i = 0; i < 4; i++)
        k += ac_money_tree_used(c->s, i);
    snprintf(o, n, "%d of 4 used", k);
}
static void ed_mtree(pctx_t *c)
{
    ac_reset_money_tree(c->s);
}
static void sh_bugoff(pctx_t *c, char *o, size_t n)
{
    snprintf(o, n, "%d", ac_get_bugoff_score(c->s));
}
static void ed_bugoff(pctx_t *c)
{
    int64_t v = ac_get_bugoff_score(c->s);
    if (ui_number("Bug-Off leader", "Score of the leader (0-100)", &v, 0, 100)) ac_set_bugoff_score(c->s, (int)v);
}
static void sh_fishsz(pctx_t *c, char *o, size_t n)
{
    int v = ac_get_fishing_size(c->s);
    snprintf(o, n, "%d.%d in", v / 10, v % 10);
}
static void ed_fishsz(pctx_t *c)
{
    int64_t v = ac_get_fishing_size(c->s);
    if (ui_number("Fishing tourney leader", "Length in tenths of an inch", &v, 0, 9999))
        ac_set_fishing_size(c->s, (int)v);
}
static void sh_pwdays(pctx_t *c, char *o, size_t n)
{
    int v = ac_get_public_works_days(c->s);
    if (v == 255)
        snprintf(o, n, "no vote");
    else
        snprintf(o, n, "%d", v);
}
static void ed_pwdays(pctx_t *c)
{
    int64_t v = ac_get_public_works_days(c->s);
    if (ui_number("Public works vote", "Days left in the vote (255: none)", &v, 0, 255))
        ac_set_public_works_days(c->s, (int)v);
}
static void sh_hvar(pctx_t *c, char *o, size_t n)
{
    snprintf(o, n, "%d", ac_get_house_variant(c->s));
}
static void ed_hvar(pctx_t *c)
{
    int64_t v = ac_get_house_variant(c->s);
    if (ui_number("Villager houses", "Look of the villagers' houses (0-4)", &v, 0, 4))
        ac_set_house_variant(c->s, (int)v);
}

static void ed_islands(pctx_t *c);

static const field_t TOWN_FIELDS[] = {
    {"Island", NULL, ed_islands, has_island},
    {"Nook's store style", sh_nook, ed_nook, only_accf},
    {"Nook's shop level", sh_shoplevel, ed_shoplevel, only_gc},
    {"Native fruit", sh_fruit, ed_fruit, NULL},
    {"Weather", sh_weather, ed_weather, only_gc},
    {"Train station", sh_station, ed_station, only_gc},
    {"Grass style", sh_grass, ed_grass, NULL},
    {"Gate style", sh_gate, ed_gate, only_accf},
    {"Donations", sh_don, ed_don, only_accf},
    {"Perfect town days", sh_perfect, ed_perfect, only_accf},
    {"Public works vote days", sh_pwdays, ed_pwdays, only_accf},
    {"Clock offset", sh_clock, ed_clock, only_accf},
    {"Reset money tree chances", sh_mtree, ed_mtree, only_accf},
    {"Bug-Off leader score", sh_bugoff, ed_bugoff, only_accf},
    {"Fishing tourney leader size", sh_fishsz, ed_fishsz, only_accf},
    {"Visitor: Sunday", sh_vis0, ed_vis0, only_accf},
    {"Visitor: Monday", sh_vis1, ed_vis1, only_accf},
    {"Visitor: Tuesday", sh_vis2, ed_vis2, only_accf},
    {"Visitor: Wednesday", sh_vis3, ed_vis3, only_accf},
    {"Visitor: Thursday", sh_vis4, ed_vis4, only_accf},
    {"Visitor: Friday", sh_vis5, ed_vis5, only_accf},
    {"Visitor: Saturday", sh_vis6, ed_vis6, only_accf},
    {"Villager house look", sh_hvar, ed_hvar, only_accf},
    {"Clear sold-out flags", NULL, ed_soldout, only_accf},
    {"Town flags (64)", NULL, ed_tflags, only_accf},
    {"Town map", NULL, ed_townmap, NULL},
    {"Town tasks", NULL, ed_towntasks, only_accf},
    {"Town layout file", NULL, ed_townlayout, only_accf},
    {"Acres", NULL, ed_acres, NULL},
    {"Buildings", NULL, ed_buildings, only_accf},
    {"Signs", NULL, ed_signs, only_accf},
};

void ed_town(ac_save_t *s)
{
    pctx_t c = {s, 0};
    run_form("Town", TOWN_FIELDS, sizeof TOWN_FIELDS / sizeof TOWN_FIELDS[0], &c);
}

/* ====================================================================== storage */

typedef struct {
    const char *name;
    int (*get)(const ac_save_t *, uint16_t *);
    void (*set)(ac_save_t *, const uint16_t *, int);
} store_t;

static void ed_store_one(ac_save_t *s, const char *name, int (*get)(const ac_save_t *, uint16_t *),
                         void (*set)(ac_save_t *, const uint16_t *, int), int cols)
{
    uint16_t v[64];
    int n = get(s, v);
    if (n > 0 && edit_slots(s, name, v, n, cols))
        set(s, v, n);
    else if (n <= 0)
        ui_message(name, "This game doesn't have that.");
}

void ed_storage(ac_save_t *s)
{
    static const char *const items[] = {"Lost & Found", "Recycle bin", "Nook's store items"};
    int cur = 0;
    for (;;) {
        int r = ui_menu("Shops and storage", items, 3, cur);
        if (r < 0) return;
        cur = r;
        if (r == 0)
            ed_store_one(s, ac_is_gc(s) ? "Police station lost & found" : "Lost & Found", ac_get_lost_found,
                         ac_set_lost_found, 1);
        if (r == 1) ed_store_one(s, "Recycle bin", ac_get_recycle_bin, ac_set_recycle_bin, 1);
        if (r == 2) ed_store_one(s, "Nook's store", ac_get_nook_items, ac_set_nook_items, ac_is_gc(s) ? 1 : 6);
    }
}

/* ====================================================================== houses */

static void house_row(int i, char *out, size_t n, void *ctx)
{
    ac_save_t *s = ctx;
    char nm[64];
    ac_get_player_name(s, i, nm, sizeof nm);
    snprintf(out, n, "House %d  (%s)", i + 1, nm);
}

void ed_houses(ac_save_t *s)
{
    if (!s->prof.house_start) {
        ui_message("Houses", "This game has no houses.");
        return;
    }
    int cur = 0;
    for (;;) {
        int h = ui_list("Houses", s->prof.house_count, house_row, s, cur, "A: Open  B: Back", 0, NULL);
        if (h < 0) return;
        cur = h;
        static char names[6][24];
        const char *rooms[6];
        for (int r = 0; r < s->prof.room_count && r < 6; r++) {
            if (ac_is_accf(s))
                snprintf(names[r], sizeof names[r], "Floor %d %c", r / 2 + 1, 'A' + r % 2);
            else
                snprintf(names[r], sizeof names[r], "%s", r == 0 ? "Entry room" : r == 1 ? "Second floor" : "Basement");
            rooms[r] = names[r];
        }
        int rc = 0;
        for (;;) {
            rc = ui_menu("Rooms", rooms, s->prof.room_count, rc);
            if (rc < 0) break;
            uint16_t v[256];
            int n = ac_get_house_room(s, h, rc, v);
            if (edit_slots(s, rooms[rc], v, n, 16)) ac_set_house_room(s, h, rc, v, n);
        }
    }
}

/* ====================================================================== villagers */

typedef struct {
    ac_save_t *s;
} vctx_t;

static void vill_row(int i, char *out, size_t n, void *ctx)
{
    ac_save_t *s = ctx;
    char t[40];
    int id = ac_get_resident_id(s, i);
    if (ac_is_gc(s) && i >= 15)
        snprintf(out, n, "Islander%s%-2d %04X  %s", ac_island_count(s) > 1 ? " " : "  ",
                 ac_island_count(s) > 1 ? i - 14 : 0, id, ac_npc_name(s, id, t, sizeof t));
    else
        snprintf(out, n, "Slot %2d  %04X  %s", i + 1, id, ac_npc_name(s, id, t, sizeof t));
}

/* pack.bin: a 32-byte header, then 408-byte entries in id order, each starting with its id. 12 ids (280, 297, ...)
 * have no entry, so an entry's place is not its id: look it up. */
static const uint8_t *pack_entry(const uint8_t *pack, size_t len, int id)
{
    if (!pack || len < 32) return NULL;
    int lo = 0, hi = (int)((len - 32) / 408) - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        const uint8_t *e = pack + 32 + (size_t)m * 408;
        int eid = e[0] << 8 | e[1];
        if (eid == id) return e;
        if (eid < id)
            lo = m + 1;
        else
            hi = m - 1;
    }
    return NULL;
}

static void edit_item_field(ac_save_t *s, int slot, int field, const char *title)
{
    if (ac_get_villager_item(s, slot, field) < 0) {
        ui_message(title, "This game doesn't store that.");
        return;
    }
    int v;
    if (field == 4) {
        uint32_t x = ac_get_villager_item(s, slot, field);
        if (ui_hex(title, "K.K. song item code", &x, 4)) ac_set_villager_item(s, slot, field, x);
    } else if (pick_item(s, title, ac_get_villager_item(s, slot, field), &v))
        ac_set_villager_item(s, slot, field, v);
}

static void villager_menu(ac_save_t *s, int slot, const uint8_t *pack, size_t packlen)
{
    /* the GameCube games number personalities in another order (ac-decomp mNpc_LOOKS_*, ACSE) */
    static const char *const PERS_ACCF[] = {"Lazy", "Jock", "Cranky", "Normal", "Peppy", "Snooty"};
    static const char *const PERS_GC[] = {"Normal", "Peppy", "Lazy", "Jock", "Cranky", "Snooty"};
    const char *const *PERS = ac_is_gc(s) ? PERS_GC : PERS_ACCF;
    for (;;) {
        char t[40], cp[64], nm[40], line[7][96];
        int id = ac_get_resident_id(s, slot);
        ac_get_villager_catchphrase(s, slot, cp, sizeof cp);
        snprintf(line[0], sizeof line[0], "Villager: %04X %s", id, ac_npc_name(s, id, t, sizeof t));
        snprintf(line[1], sizeof line[1], "Catchphrase: %s", cp);
        snprintf(line[2], sizeof line[2], "Personality: %s",
                 ac_get_villager_personality(s, slot) < 6 ? PERS[ac_get_villager_personality(s, slot)] : "?");
        int bm = 0, bd = 0, st = ac_get_villager_state(s, slot);
        bool accf = ac_get_villager_birthday(s, slot, &bm, &bd);
        ac_get_villager_name(s, slot, nm, sizeof nm);
        snprintf(line[3], sizeof line[3], "Name: %s", nm);
        snprintf(line[4], sizeof line[4], "Birthday: %d/%d", bm, bd);
        snprintf(line[5], sizeof line[5], "Moving out: %s", ac_get_villager_moving_out(s, slot) ? "yes" : "no");
        const char *m[16];
        int n = 0, act[16];
#define ADD(label, a) (m[n] = (label), act[n++] = (a))
        ADD(line[0], 0);
        ADD(line[1], 1);
        ADD(line[2], 2);
        if (accf) {
            ADD(line[3], 9);
            ADD(line[4], 10);
        }
        ADD("Shirt", 3);
        if (ac_supports_villager_room(s)) {
            ADD("Umbrella", 4);
            ADD("Wallpaper", 5);
            ADD("Flooring", 6);
            ADD("K.K. song", 7);
            ADD("Furniture", 8);
        }
        if (accf) {
            ADD("Gift furniture (4)", 11);
            ADD("Held item", 12);
            ADD(line[5], 13);
            ADD("Friendship with a player", 14);
        }
#undef ADD
        char title[64];
        snprintf(title, sizeof title, "Villager slot %d%s", slot + 1,
                 st == 0xC0   ? " (just moved in)"
                 : st == 0x80 ? " (frozen: moved away)"
                              : "");
        int r = ui_menu(title, m, n, 0);
        if (r < 0) return;
        r = act[r];
        if (r == 0) {
            int nid;
            if (!pick_npc(s, id, &nid)) continue;
            bool real = nid != 0xFFFF && ac_is_accf(s);
            if (real && !pack_entry(pack, packlen, nid)) pack_ask(&pack, &packlen);
            const uint8_t *pe = real ? pack_entry(pack, packlen, nid) : NULL;
            if (pe) {
                ac_write_villager_template(s, slot, nid, pe,
                                           408); /* names, catchphrases, outfit, species, personality */
                if (!ac_write_villager_model(s, slot, villager_model(nid)))
                    ui_message(
                        "Villager data",
                        "Written, but there's no model for this villager id, so they may still look like the old resident.");
            } else {
                ac_set_resident_id(s, slot, nid);
                if (real)
                    ui_message(
                        "Villager data",
                        "Only the villager ID was written, and the game ignores that on its own. Put pack.bin in ACToolkit/ on the SD card (or load it from the main menu) and replace the villager again.");
            }
        } else if (r == 1) {
            ui_text("Catchphrase", cp, ac_is_gc(s) ? s->prof.v_catchphrase_max : 10)
                ? ac_set_villager_catchphrase(s, slot, cp)
                : (void)0;
        } else if (r == 2) {
            int v = ac_get_villager_personality(s, slot);
            if (ui_choice("Personality", PERS, 6, &v)) ac_set_villager_personality(s, slot, v);
        } else if (r == 3)
            edit_item_field(s, slot, 0, "Shirt");
        else if (r == 4)
            edit_item_field(s, slot, 1, "Umbrella");
        else if (r == 5)
            edit_item_field(s, slot, 2, "Wallpaper");
        else if (r == 6)
            edit_item_field(s, slot, 3, "Flooring");
        else if (r == 7)
            edit_item_field(s, slot, 4, "K.K. song");
        else if (r == 8) {
            uint16_t v[11];
            if (ac_get_villager_furniture(s, slot, v) && edit_slots(s, "Villager furniture", v, 11, 1))
                ac_set_villager_furniture(s, slot, v);
        } else if (r == 9) {
            if (ui_text("Name (every language that matches it changes too)", nm, 8) && nm[0])
                ac_set_villager_name(s, slot, nm);
        } else if (r == 10) {
            int64_t mo = bm >= 1 && bm <= 12 ? bm : 1, dy = bd >= 1 && bd <= 31 ? bd : 1;
            if (ui_number("Birthday", "Month", &mo, 1, 12) && ui_number("Birthday", "Day", &dy, 1, 31))
                ac_set_villager_birthday(s, slot, mo, dy);
        } else if (r == 11) {
            uint16_t v[4];
            if (ac_get_villager_gifts(s, slot, v) && edit_slots(s, "Gift furniture", v, 4, 1))
                ac_set_villager_gifts(s, slot, v);
        } else if (r == 12) {
            int v;
            if (pick_item(s, "Held item", ac_get_villager_held(s, slot), &v)) ac_set_villager_held(s, slot, v);
        } else if (r == 13) {
            ac_set_villager_moving_out(s, slot, !ac_get_villager_moving_out(s, slot));
        } else if (r == 14) {
            char pn[4][48];
            const char *pm[4];
            int idx[4], np = 0;
            for (int q = 0; q < 4; q++) {
                int fr = 0;
                if (ac_get_villager_friendship(s, slot, q, &fr) < 0) continue;
                char nme[40];
                ac_get_player_name(s, q, nme, sizeof nme);
                snprintf(pn[np], sizeof pn[np], "%s: %d", nme, fr);
                pm[np] = pn[np];
                idx[np++] = q;
            }
            if (!np) {
                ui_message("Friendship", "This villager doesn't know any of the players yet.");
                continue;
            }
            int c = ui_menu("Friendship with", pm, np, 0);
            if (c < 0) continue;
            int64_t v = 0;
            int fr = 0;
            ac_get_villager_friendship(s, slot, idx[c], &fr);
            v = fr;
            if (ui_number("Friendship", "-128 to 127", &v, -128, 127))
                ac_set_villager_friendship(s, slot, idx[c], (int)v);
        }
    }
}

void ed_villagers(ac_save_t *s, const uint8_t *pack, size_t packlen)
{
    int cur = 0;
    for (;;) {
        int r = ui_list("Villagers", ac_villager_count(s), vill_row, s, cur, "A: Edit  B: Back", 0, NULL);
        if (r < 0) return;
        cur = r;
        villager_menu(s, r, pack, packlen);
    }
}

/* ---- GameCube islands (ACSE's island editor): the two acres of items with a buried layer, the acres, the cabana,
 * the islander, and on e+ (an island a player) whether it's been bought */
static void ed_island_map(ac_save_t *s, int isl)
{
    const int W = 32, H = 16, cell = 17, ox = 20, oy = 60, rx = ox + W * cell + 14, rw = ui_screen_w() - rx - 12;
    int cx = 0, cy = 0, brush = s->prof.empty_item;
    bool buried = false;
    for (;;) {
        u32 k = ui_begin();
        k |= ui_page("Island map", "A: Paint  2: Grab  +: Brush  1: Layer  HOME: Find  -: Next  B: Back");
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                rgb_t c = buried ? (ac_island_buried(s, isl, x, y) ? (rgb_t){255, 140, 0} : (rgb_t){40, 40, 40})
                                 : gc_color(ac_island_item(s, isl, (x / 16) * 256 + y * 16 + x % 16));
                ui_fill(ox + x * cell, oy + y * cell, cell - 1, cell - 1, c.r, c.g, c.b);
            }
        ui_fill(ox + 16 * cell - 1, oy, 1, H * cell, 200, 200, 220); /* the acre border */
        int hx, hy;
        bool ptr = ui_pointer(&hx, &hy),
             onmap = ptr && hx >= ox && hx < ox + W * cell && hy >= oy && hy < oy + H * cell;
        if (onmap) cx = (hx - ox) / cell, cy = (hy - oy) / cell;
        ui_box(ox + cx * cell - 1, oy + cy * cell - 1, cell + 1, cell + 1, 255, 40, 40);
        int idx = (cx / 16) * 256 + cy * 16 + cx % 16, code = ac_island_item(s, isl, idx);
        char t[48];
        ui_label(ox, oy + H * cell + 12, 17, 0xFFD860FF, "(%d, %d)  %04X  %.28s%s", cx, cy, code,
                 item_str(s, code, t, sizeof t), ac_island_buried(s, isl, cx, cy) ? "  (buried)" : "");
        ui_label(rx, oy, 15, 0x96A2BCFF, "%s layer", buried ? "Buried" : "Items");
        ui_label(rx, oy + 24, 15, 0x96A2BCFF, "Brush %04X", brush);
        ui_label(rx, oy + 42, 15, 0xECF0F8FF, "%.20s", item_str(s, brush, t, sizeof t));
        bool bl = ui_button(rx, oy + 76, rw, 34, "Next layer");
        bool bb = ui_button(rx, oy + 118, rw, 34, "Pick brush...");
        bool bg = ui_button(rx, oy + 160, rw, 34, "Grab item");
        bool bk = ui_button(rx, oy + 202, rw, 34, "Back");
        ui_end();
        bool a_press = (k & UI_A) && (!ptr || onmap);
        bool a = a_press || (ui_pointer_down() && onmap) || ((ui_held() & UI_A) && (k & UI_ANY_DIR));
        if (k & UI_UP) cy = cy > 0 ? cy - 1 : cy;
        if (k & UI_DOWN) cy = cy < H - 1 ? cy + 1 : cy;
        if (k & UI_LEFT) cx = cx > 0 ? cx - 1 : cx;
        if (k & UI_RIGHT) cx = cx < W - 1 ? cx + 1 : cx;
        if (bk || (k & UI_B)) return;
        map_search(s, k, W, H, island_code_at, isl, &cx, &cy);
        if ((k & UI_ONE) || bl) buried = !buried;
        if ((k & UI_TWO) || bg) brush = code;
        if ((k & UI_PLUS) || bb) {
            int it;
            if (pick_item(s, "Brush item", brush, &it)) brush = it;
        }
        if (a && buried) {
            if (a_press) ac_toggle_island_buried(s, isl, cx, cy);
        } else if (a)
            ac_set_island_item(s, isl, idx, brush);
    }
}

static void ed_islands(pctx_t *c)
{
    ac_save_t *s = c->s;
    int isl = 0;
    if (ac_island_count(s) > 1) { /* e+: each player has an island */
        char nm[4][48];
        const char *m[4];
        for (int i = 0; i < 4; i++) {
            char pn[32], in[32];
            ac_get_player_name(s, i, pn, sizeof pn);
            ac_get_island_name_at(s, i, in, sizeof in);
            snprintf(nm[i], sizeof nm[i], "%s's island: %s", pn[0] ? pn : "(no player)", in[0] ? in : "-");
            m[i] = nm[i];
        }
        if ((isl = ui_menu("Which island?", m, 4, 0)) < 0) return;
    }
    static const char *const EP_ACRES[] = {"Acre 1", "Acre 2", "Acre 3", "Acre 4"};
    for (int pick = 0;;) {
        char l[6][80], t[40], a[40];
        const char *m[8];
        int n = 0;
        ac_get_island_name_at(s, isl, t, sizeof t);
        ui_ascii(a, sizeof a, t[0] ? t : "-");
        snprintf(l[0], sizeof l[0], "Name: %s", a);
        m[n++] = l[0];
        m[n++] = "Island map (items, buried)";
        if (ac_is_eplus(s))
            snprintf(l[1], sizeof l[1], "Acres: left %d, right %d", ac_get_island_acre(s, isl, 0) + 1,
                     ac_get_island_acre(s, isl, 1) + 1);
        else
            snprintf(l[1], sizeof l[1], "Acres: %04X, %04X", ac_get_island_acre(s, isl, 0),
                     ac_get_island_acre(s, isl, 1));
        m[n++] = l[1];
        m[n++] = "Cabana";
        int vid = ac_get_resident_id(s, ac_islander_slot(s, isl));
        snprintf(l[2], sizeof l[2], "Islander: %s", ac_npc_name(s, vid, t, sizeof t));
        m[n++] = l[2];
        if (ac_is_eplus(s)) {
            snprintf(l[3], sizeof l[3], "Bought: %s", ac_island_bought(s, isl) ? "yes" : "no");
            m[n++] = l[3];
        }
        pick = ui_menu("Island", m, n, pick);
        if (pick < 0) return;
        if (pick == 0) {
            ac_get_island_name_at(s, isl, t, sizeof t);
            if (ui_text("Island name", t, ac_is_eplus(s) ? 6 : 8)) ac_set_island_name_at(s, isl, t);
        } else if (pick == 1)
            ed_island_map(s, isl);
        else if (pick == 2) {
            for (int side = 0; side < 2; side++) {
                const char *title = side ? "Right acre" : "Left acre";
                if (ac_is_eplus(s)) {
                    int v = ac_get_island_acre(s, isl, side);
                    if (v < 0 || v > 3) v = 0;
                    if (ui_choice(title, EP_ACRES, 4, &v)) ac_set_island_acre(s, isl, side, v);
                } else {
                    uint32_t v = ac_get_island_acre(s, isl, side);
                    if (ui_hex(title, "Island acre ID", &v, 4)) ac_set_island_acre(s, isl, side, v);
                }
            }
        } else if (pick == 3) {
            uint16_t v[256];
            int k = ac_get_island_cabana(s, isl, v);
            if (k && edit_slots(s, "Cabana", v, k, 16)) ac_set_island_cabana(s, isl, v, k);
        } else if (pick == 4)
            villager_menu(s, ac_islander_slot(s, isl), NULL, 0);
        else if (pick == 5)
            ac_set_island_bought(s, isl, !ac_island_bought(s, isl));
    }
}

/* ====================================================================== stalk market */

static const char *const TREND[] = {"Decreasing", "Random", "Small spike", "Large spike", "Deluxe 5"};
static const char *const DAYS[] = {"Mon AM", "Mon PM", "Tue AM", "Tue PM", "Wed AM", "Wed PM", "Thu AM",
                                   "Thu PM", "Fri AM", "Fri PM", "Sat AM", "Sat PM", "(14)",   "(15)"};
static const char *const DAYS_GC[] = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};

static void stalk_row(int i, char *out, size_t n, void *ctx)
{
    ac_save_t *s = ctx;
    uint32_t v[16];
    ac_get_turnip_sell(s, v);
    if (i == 0)
        snprintf(out, n, "Joan's buy price (Sunday): %u", (unsigned)ac_get_turnip_buy(s));
    else if (i <= s->prof.stalk_sell_count)
        snprintf(out, n, "Sell %-9s %u", ac_is_gc(s) ? DAYS_GC[i - 1] : DAYS[i - 1], (unsigned)v[i - 1]);
    else {
        int p = ac_get_turnip_pattern(s);
        snprintf(out, n, "Trend: %s", p >= 0 && p <= s->prof.stalk_pattern_max ? TREND[p] : "?");
    }
}

void ed_stalk(ac_save_t *s)
{
    int cur = 0, nsell = s->prof.stalk_sell_count;
    for (;;) {
        int r = ui_list("Stalk market", nsell + 2, stalk_row, s, cur, "A: Edit  B: Back", 0, NULL);
        if (r < 0) return;
        cur = r;
        if (r == 0) {
            uint32_t v = ac_get_turnip_buy(s);
            if (ask_u32("Buy price", "Joan's price per turnip", &v, ac_is_gc(s) ? 65535 : 0xFFFFFFFF))
                ac_set_turnip_buy(s, v);
        } else if (r <= nsell) {
            uint32_t v[16];
            ac_get_turnip_sell(s, v);
            if (ask_u32("Sell price", "Nook's price per turnip", &v[r - 1], ac_is_gc(s) ? 65535 : 0xFFFFFFFF))
                ac_set_turnip_sell(s, v, nsell);
        } else {
            int p = ac_get_turnip_pattern(s);
            if (p < 0 || p > s->prof.stalk_pattern_max) p = 0;
            if (ui_choice("Trend", TREND, s->prof.stalk_pattern_max + 1, &p)) ac_set_turnip_pattern(s, p);
        }
    }
}

/* ====================================================================== collections (museum, encyclopedia) */

void ed_collections(ac_save_t *s)
{
    if (ac_is_gc(s)) {
        ui_message(
            "Collections",
            "The museum and encyclopedia editors are for City Folk saves. The catalog and K.K. songs are under each player.");
        return;
    }
    static const char *const names[] = {"Fossils", "Fish", "Insects", "Art"};
    int cur = 0;
    for (;;) {
        char l[MUSEUM_KINDS + 4][64];
        const char *m[MUSEUM_KINDS + 4];
        for (int k = 0; k < MUSEUM_KINDS; k++) {
            uint8_t v[64];
            int n = ac_get_museum(s, k, v), have = 0;
            for (int i = 0; i < n; i++)
                have += v[i] != 0;
            snprintf(l[k], sizeof l[k], "Museum: %-8s %2d / %2d donated", names[k], have, n);
            m[k] = l[k];
        }
        m[MUSEUM_KINDS] = "Fill the museum";
        m[MUSEUM_KINDS + 1] = "Empty the museum";
        m[MUSEUM_KINDS + 2] = "Encyclopedia: fill for a player";
        int r = ui_menu("Collections", m, MUSEUM_KINDS + 3, cur);
        if (r < 0) return;
        cur = r;
        if (r == MUSEUM_KINDS || r == MUSEUM_KINDS + 2) {
            int p = 0;
            static char pn[4][48];
            const char *pm[4];
            for (int i = 0; i < 4; i++) {
                char nm[40];
                ac_get_player_name(s, i, nm, sizeof nm);
                snprintf(pn[i], sizeof pn[i], "Player %d: %s", i + 1, ac_player_exists(s, i) ? nm : "(none)");
                pm[i] = pn[i];
            }
            if (!ui_choice(r == MUSEUM_KINDS ? "Donor" : "Player", pm, 4, &p)) continue;
            if (r == MUSEUM_KINDS)
                ac_fill_museum(s, p);
            else
                ac_fill_encyclopedia(s, p);
        } else if (r == MUSEUM_KINDS + 1) {
            if (ui_confirm("Museum", "Remove every donation?")) ac_clear_museum(s);
        }
    }
}

/* ====================================================================== DLC */

static void dlc_row(int i, char *out, size_t n, void *ctx)
{
    ac_save_t *s = ctx;
    if (!ac_dlc_valid(s, i)) {
        snprintf(out, n, "%3d  (empty)", i);
        return;
    }
    char nm[64];
    ac_dlc_name(s, i, 1, nm, sizeof nm);
    snprintf(out, n, "%3d  %04X  %-18.18s %u bells", i, ac_dlc_item_code(s, i), nm, (unsigned)ac_dlc_price(s, i));
}

static void dlc_edit(ac_save_t *s, int slot)
{
    static const char *const m[] = {"Price", "Name (all languages)", "Clone to an empty slot", "Clear this slot"};
    char nm[64];
    for (;;) {
        int r = ui_menu("DLC item", m, 4, 0);
        if (r < 0) return;
        if (r == 0) {
            uint32_t v = ac_dlc_price(s, slot);
            if (ask_u32("Price", "Price in bells", &v, 0xFFFFFFFF)) ac_set_dlc_price(s, slot, v);
        }
        if (r == 1) {
            ac_dlc_name(s, slot, 1, nm, sizeof nm);
            if (ui_text("DLC name", nm, 16))
                for (int l = 0; l < 10; l++)
                    ac_set_dlc_name(s, slot, l, nm);
        }
        if (r == 2) {
            int d = ac_find_empty_dlc_slot(s);
            if (d < 0)
                ui_message("Clone", "All 256 slots are used.");
            else
                ac_clone_dlc_slot(s, slot, d);
        }
        if (r == 3 && ui_confirm("Clear", "Empty this DLC slot?")) {
            ac_clear_dlc_slot(s, slot);
            return;
        }
    }
}

/* The 94 official items (91 sent over WiiConnect24, 3 never sent), each into the slot Nintendo used for it */
static void odlc_row(int i, char *out, size_t n, void *ctx)
{
    ac_save_t *s = ctx;
    if (i == 0) {
        snprintf(out, n, "All of them (into free official slots)");
        return;
    }
    const official_dlc_item_t *d = &official_dlc_items[i - 1];
    bool here = ac_dlc_valid(s, d->slot) && ac_dlc_item_code(s, d->slot) == d->code;
    snprintf(out, n, "%-22s %04X  slot %3d%s", d->name, d->code, d->slot,
             here                       ? "  (in the save)"
             : ac_dlc_valid(s, d->slot) ? "  (slot used)"
                                        : "");
}
static bool odlc_put(ac_save_t *s, int i, bool ask)
{
    const official_dlc_item_t *d = &official_dlc_items[i];
    const uint8_t *b = official_dlc_item(i);
    if (!b) return false;
    if (ac_dlc_valid(s, d->slot) && ac_dlc_item_code(s, d->slot) == d->code) return true;
    int slot = d->slot;
    if (ac_dlc_valid(s, slot)) { /* another item has its slot: only on request, else the first free one */
        if (!ask) return false;
        slot = ui_confirm("Slot in use",
                          "Its official slot holds another item. Replace that one? (No: use the first free slot)")
                   ? slot
                   : ac_find_empty_dlc_slot(s);
        if (slot < 0) return false;
    }
    return ac_import_dlc(s, slot, b, 0x2000);
}
static void dlc_official(ac_save_t *s)
{
    static int cur;
    int r = ui_list("Official DLC items", official_dlc_item_count + 1, odlc_row, s, cur, "A: Put in the save  B: Back",
                    0, NULL);
    if (r < 0) return;
    cur = r;
    char m[96];
    if (r == 0) {
        int n = 0;
        for (int i = 0; i < official_dlc_item_count; i++)
            n += odlc_put(s, i, false);
        snprintf(m, sizeof m, "%d of %d official items are in the save now.", n, official_dlc_item_count);
    } else
        snprintf(m, sizeof m,
                 odlc_put(s, r - 1, true) ? "Added. +: Catalog marks it for the players."
                                          : "Not added (no free slot, or it couldn't be unpacked).");
    ui_message("Official DLC items", m);
}

static bool pick_player(ac_save_t *s, int *p)
{
    char nm[4][48];
    const char *m[4];
    int idx[4], n = 0;
    for (int i = 0; i < 4; i++) {
        if (!ac_player_exists(s, i)) continue;
        char t[32];
        ac_get_player_name(s, i, t, sizeof t);
        snprintf(nm[n], sizeof nm[n], "Player %d: %s", i + 1, t);
        m[n] = nm[n], idx[n++] = i;
    }
    if (!n) {
        ui_message("Players", "This save has no players yet.");
        return false;
    }
    int r = ui_menu("Which player?", m, n, 0);
    if (r < 0) return false;
    *p = idx[r];
    return true;
}

/* The latest DLC from the RiiConnect24 server. The game keeps its downloads in wc24dl.vff in its save folder, as
 * game_data.bin (the decrypted archive), and installs them into the save itself; so that file is what gets written.
 * Or the items go straight into the DLC slots: each BITM to its official slot when that slot is free, unless the
 * save already has the item, else the first free slot. The week's design (a BITM with item id 0xFFFF, a pattern
 * rather than an item) isn't a DLC slot item, so that way leaves it out. */
static bool dlc_to_slots(ac_save_t *s, const dlcnet_set_t *set)
{
    char m[400];
    size_t o = 0;
    int put = 0, same = 0;
    for (int i = 0; i < set->count; i++) {
        const uint8_t *b = set->items[i].bitm;
        int code = ((b[8] << 8) | b[9]) * 4 + 0x9000, slot = ac_dlc_slot_for_code(s, code);
        const char *how = "already in the save";
        if (b[8] == 0xFF && b[9] == 0xFF) {
            if (o < sizeof m) {
                int w = snprintf(m + o, sizeof m - o, "%s: a design, not an item (see Patterns > Official design)\n",
                                 set->items[i].name);
                if (w > 0) o += (size_t)w < sizeof m - o ? (size_t)w : sizeof m - o;
            }
            continue;
        }
        if (slot >= 0)
            same++;
        else {
            for (int k = 0; k < official_dlc_item_count && slot < 0; k++)
                if (official_dlc_items[k].code == code && !ac_dlc_valid(s, official_dlc_items[k].slot))
                    slot = official_dlc_items[k].slot;
            if (slot < 0) slot = ac_find_empty_dlc_slot(s);
            if (slot < 0)
                how = "no free DLC slot";
            else if (!ac_import_dlc(s, slot, b, DLCNET_BITM_SIZE))
                how = "couldn't be injected";
            else {
                put++;
                how = "put in the save";
            }
        }
        if (o < sizeof m) {
            int w = snprintf(m + o, sizeof m - o, "%s (%04X): %s\n", set->items[i].name, code, how);
            if (w > 0) o += (size_t)w < sizeof m - o ? (size_t)w : sizeof m - o;
        }
    }
    if (o < sizeof m)
        snprintf(m + o, sizeof m - o, "\n%d new, %d already there.%s", put, same,
                 put ? " +: Catalog marks them for the players." : "");
    ui_message("Download DLC", m);
    return put > 0;
}

/* The region of the City Folk save on the NAND (RUUE/P/J/K -> 0..3), and the folder it is in; -1 for a save from
 * elsewhere. */
static int nand_save_region(const ac_save_t *s, char *dir, size_t n)
{
    if (strncmp(s->path, NAND_PREFIX "/title/00010000/", 5 + 16)) return -1;
    const char *id = s->path + 5 + 16, *end = strrchr(s->path, '/');
    if (!end || end < id + 8) return -1;
    snprintf(dir, n, "%.*s", (int)(end - s->path - 5), s->path + 5);
    if (!strncasecmp(id + 6, "45", 2)) return 0;
    if (!strncasecmp(id + 6, "50", 2)) return 1;
    if (!strncasecmp(id + 6, "4a", 2)) return 2;
    if (!strncasecmp(id + 6, "4b", 2)) return 3;
    return -1;
}

/* Puts the archive into the VFF held in vff (len bytes) as game_data.bin and reads it back to be sure. */
static bool vff_install(uint8_t *vff, size_t len, const dlcnet_set_t *set, const char **err)
{
    if (!vff_put(vff, len, DLCNET_VFF_FILE, set->raw, set->raw_len, err)) return false;
    size_t n = 0;
    uint8_t *chk = vff_get(vff, len, DLCNET_VFF_FILE, &n);
    bool ok = chk && n == set->raw_len && !memcmp(chk, set->raw, n);
    free(chk);
    if (!ok) *err = "The file didn't read back from the VFF.";
    return ok;
}

static void dlc_to_vff(ac_save_t *s, const dlcnet_set_t *set, const char *nand_dir)
{
    char m[500], path[320], dir[200];
    const char *err = "";
    size_t len = 0;
    uint8_t *vff = NULL;
    bool on_nand = nand_dir != NULL;
    int e = 0;
    if (on_nand) { /* the file is wc24dl.vff in lower case; try upper case too */
        static const char *const names[2] = {"wc24dl.vff", "WC24DL.VFF"};
        for (int k = 0; k < 2 && !vff; k++) {
            snprintf(path, sizeof path, "%s/%s", nand_dir, names[k]);
            vff = nand_read(path, &len, &e);
        }
        if (!vff) {
            snprintf(
                m, sizeof m,
                "Couldn't open wc24dl.vff in the game's save folder on the NAND (error %d).\n\nThe game creates it the first time it goes online with WiiConnect24 on.",
                e);
            ui_message("Download DLC", m);
            return;
        }
    } else {
        ui_message(
            "Download DLC",
            "This save isn't on the NAND. Pick the game's wc24dl.vff (extracted from its save data); it is changed in place.");
        if (!browse_file("Pick wc24dl.vff", path, sizeof path)) return;
        vff = read_whole(path, &len);
        if (!vff) {
            ui_message("Download DLC", "Couldn't read that file.");
            return;
        }
    }
    /* a copy of the old VFF first */
    if (sd_dir(dir, sizeof dir)) {
        char bk[300];
        snprintf(bk, sizeof bk, "%s/wc24dl-%lu.bak", dir, (unsigned long)time(NULL));
        if (!write_whole(bk, vff, len) && !ui_confirm("No backup", "The backup could not be written. Go on anyway?")) {
            free(vff);
            return;
        }
    } else if (!ui_confirm("No backup", "There's no SD card or USB drive to back wc24dl.vff up to. Go on anyway?")) {
        free(vff);
        return;
    }

    bool ok = vff_install(vff, len, set, &err);
    char emsg[256];
    if (ok) {
        if (on_nand) {
            ok = nand_write(path, vff, len, &e);
            if (!ok) {
                snprintf(emsg, sizeof emsg, "Writing to the NAND failed (error %d).%s", e,
                         e == -102 ? " This IOS doesn't let the app write to the save folder." : "");
                err = emsg;
            } else {
                size_t cl;
                uint8_t *chk = nand_read(path, &cl, &e); /* read it back: a bad write would only show up in the game */
                ok = chk && cl == len && !memcmp(chk, vff, len);
                free(chk);
                if (!ok) err = "The NAND didn't keep what was written (it reads back different).";
            }
        } else if (!(ok = write_whole(path, vff, len)))
            err = "Couldn't write the file back.";
    }
    free(vff);
    if (!ok) {
        snprintf(m, sizeof m, "Not done: %s", err);
        ui_message("Download DLC", m);
        return;
    }
    ui_message(
        "Download DLC",
        "Done. game_data.bin is in wc24dl.vff: the game installs it into the save itself, the next time it starts with WiiConnect24 on.");
    (void)s;
}

static void dlc_download(ac_save_t *s)
{
    static int region;
    static dlcnet_set_t set; /* zeroed once; dlcnet_free keeps it clean */
    char nand_dir[200];
    int nr = nand_save_region(s, nand_dir, sizeof nand_dir);
    if (nr >= 0)
        region = nr; /* the game only takes its own region's DLC */
    else {
        int r = ui_menu("Which region's DLC?", dlcnet_region_names, DLCNET_REGIONS, region);
        if (r < 0) return;
        region = r;
    }
    const char *err = "";
    if (!dlcnet_fetch(region, &set, &err)) {
        ui_message("Download DLC", err);
        return;
    }
    static const char *const where[] = {"Into the game's download file, wc24dl.vff (the game installs it)",
                                        "Straight into this save's DLC slots"};
    int w = ui_menu("Put the DLC", where, 2, 0);
    if (w == 0)
        dlc_to_vff(s, &set, nr >= 0 ? nand_dir : NULL);
    else if (w == 1)
        dlc_to_slots(s, &set);
    dlcnet_free(&set);
}

static void dlc_more(ac_save_t *s)
{
    static const char *const m[] = {
        "Official items (Nintendo)...", "Give the DLC items to a player (empty pocket slots)",
        "Check for DLC items that would crash the game", "Download the latest DLC (nwcs.wii.rc24.xyz)..."};
    int r = ui_menu("DLC", m, 4, 0);
    if (r == 3)
        dlc_download(s);
    else if (r == 0)
        dlc_official(s);
    else if (r == 1) {
        int p = 0;
        if (!pick_player(s, &p)) return;
        char t[96];
        snprintf(t, sizeof t, "%d DLC item(s) put into the pockets.", ac_give_dlc_to_pockets(s, p));
        ui_message("DLC", t);
    } else if (r == 2) {
        static char rep[1400];
        int n = ac_dlc_orphans(s, rep, sizeof rep);
        ui_message("DLC check", n ? rep : "Every DLC item in the save has its DLC slot.");
    }
}

void ed_dlc(ac_save_t *s)
{
    if (!s->prof.has_dlc) {
        ui_message("DLC", "Only City Folk saves have downloadable content.");
        return;
    }
    int cur = 0;
    for (;;) {
        u32 key;
        char hint[100];
        snprintf(hint, sizeof hint, "A:Edit 1:Import 2:New -:More +:Catalog (%d used)", ac_dlc_count(s));
        int r = ui_list("Downloadable content", DLC_SLOT_COUNT, dlc_row, s, cur, hint,
                        UI_ONE | UI_TWO | UI_PLUS | UI_MINUS, &key);
        if (r < 0) return;
        cur = r;
        if (key & UI_MINUS)
            dlc_more(s);
        else if (key & UI_ONE) {
            char path[320];
            if (!browse_file("Pick a DLC .bin", path, sizeof path)) continue;
            size_t len;
            uint8_t *b = read_whole(path, &len);
            int slot = ac_dlc_valid(s, r) ? ac_find_empty_dlc_slot(s) : r;
            if (!b || len < 0x18C || memcmp(b, "BITM", 4))
                ui_message("Import", "That isn't a usable BITM file.");
            else if (slot < 0)
                ui_message("Import", "No DLC slot is free.");
            else if (
                !ac_bitm_crc_ok(b, len) &&
                !ui_confirm(
                    "Checksum mismatch",
                    "This BITM file's checksum doesn't match - it may be corrupt and could crash the game. Inject it anyway?")) {
                /* user declined; leave the save untouched */
            } else if (!ac_import_dlc(s, slot, b, len))
                ui_message("Import", "That BITM file couldn't be injected.");
            free(b);
        } else if (key & UI_TWO) {
            int slot = ac_dlc_valid(s, r) ? ac_find_empty_dlc_slot(s) : r;
            char nm[40] = "New item";
            int64_t id = 0, price = 0;
            if (slot < 0 || !ui_text("New DLC item name", nm, 16)) continue;
            if (!ui_number("Base item ID", "Item code = id * 4 + 0x9000", &id, 0, 0xFFFF)) continue;
            if (!ui_number("Price", "Price in bells", &price, 0, 999999)) continue;
            int tpl = -1;
            for (int i = 0; i < DLC_SLOT_COUNT; i++)
                if (ac_dlc_valid(s, i)) {
                    tpl = i;
                    break;
                }
            ac_create_dlc_entry(s, slot, nm, id, price, 0, 0, 16, tpl);
        } else if (key & UI_PLUS) {
            int tot = 0;
            for (int p = 0; p < 4; p++)
                if (ac_player_exists(s, p)) tot += ac_patch_catalog_for_dlc(s, p);
            char m[64];
            snprintf(m, sizeof m, "Marked %d catalog entries for the players.", tot);
            ui_message("Catalog", m);
        } else if (ac_dlc_valid(s, r))
            dlc_edit(s, r);
    }
}

/* ====================================================================== tools */

static void show_analysis(ac_save_t *s)
{
    static analysis_t a;
    ac_analyze(s, &a);
    char page[2400];
    size_t o = 0;
    o += snprintf(page + o, sizeof page - o, "%s\n\n", s->prof.display_name);
    for (int i = 0; i < a.nglobal && o < sizeof page - 80; i++)
        o += snprintf(page + o, sizeof page - o, "%-22s %5d / %-5d %3d%%\n", a.global[i].name, a.global[i].used,
                      a.global[i].total, a.global[i].total ? a.global[i].used * 100 / a.global[i].total : 0);
    ui_message("Slot analyzer", page);
    for (int p = 0; p < a.nplayers; p++) {
        o = snprintf(page, sizeof page, "%s\n\n", a.players[p].name);
        for (int i = 0; i < a.players[p].ncat && o < sizeof page - 80; i++)
            o += snprintf(page + o, sizeof page - o, "%-22s %5d / %-5d %3d%%\n", a.players[p].cat[i].name,
                          a.players[p].cat[i].used, a.players[p].cat[i].total,
                          a.players[p].cat[i].total ? a.players[p].cat[i].used * 100 / a.players[p].cat[i].total : 0);
        ui_message("Slot analyzer: player", page);
    }
}

static void convert(ac_save_t *s)
{
    ac_save_t d;
    ac_init(&d);
    bool ok;
    const char *name;
    if (ac_is_eplus(s))
        ok = ac_convert_eplus_to_gafe(s, &d), name = "gafe";
    else if (s->game_type == GT_GC_VANILLA || s->game_type == GT_GC_DELUXE)
        ok = ac_convert_gafe_to_eplus(s, &d), name = "eplus";
    else {
        ui_message("Convert", "Only the GameCube games convert (e+ <-> Animal Crossing).");
        return;
    }
    if (!ok) {
        ui_message("Convert", "The conversion failed.");
        return;
    }
    char dir[200], path[260];
    if (!sd_dir(dir, sizeof dir)) {
        ui_message("Convert", "No SD card or USB drive to write the converted save to.");
        ac_free(&d);
        return;
    }
    snprintf(path, sizeof path, "%s/converted-%s.gci", dir, name);
    if (ac_save(&d, path)) {
        char m[300];
        snprintf(m, sizeof m,
                 "Converted save written to\n%s\n\nIt is a .gci: copy it to a memory card with your usual tool.", path);
        ui_message("Convert", m);
    } else
        ui_message("Convert", "Couldn't write the converted save.");
    ac_free(&d);
}

/* ---- the save inspector: the save's parts, by name, for its region list and readout */
typedef struct {
    insp_region_t *r;
    char (*name)[40];
    int n, max;
} regions_t;

static void reg(regions_t *R, size_t off, size_t len, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static void reg(regions_t *R, size_t off, size_t len, const char *fmt, ...)
{
    if (R->n >= R->max || !len) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(R->name[R->n], sizeof R->name[0], fmt, ap);
    va_end(ap);
    R->r[R->n] = (insp_region_t){R->name[R->n], off, len};
    R->n++;
}

static void build_regions(const ac_save_t *s, regions_t *R)
{
    const ac_profile_t *p = &s->prof;
    char t[40];
    reg(R, s->save_start, p->save_payload_size, "Save data");
    if (ac_is_gc(s)) {
        reg(R, ac_soff(s, p->checksum_offset), 2, "Checksum");
        if (s->save_start + 2 * (size_t)p->save_payload_size <= s->len)
            reg(R, s->save_start + p->save_payload_size, p->save_payload_size, "Second copy (written on save)");
    }
    int cs = ac_is_accf(s) ? 2 : 1; /* bytes a character */
    for (int i = 0; i < p->player_count; i++) {
        size_t o = ac_player_offset(s, i);
        reg(R, o, p->player_stride, "Player %d", i + 1);
        reg(R, o + p->p_name, p->p_name_max * cs, "Player %d name", i + 1);
        reg(R, o + p->p_wallet, 4, "Player %d wallet", i + 1);
        reg(R, o + p->p_bank, 4, "Player %d bank", i + 1);
        if (p->p_debt) reg(R, o + p->p_debt, 4, "Player %d debt", i + 1);
        if (ac_is_accf(s)) {
            reg(R, o + 0x114C, 4, "Player %d HRA score", i + 1);
            reg(R, o + 0x7FC0, 6, "Player %d Nook points (now, lifetime, best)", i + 1);
            reg(R, o + 0x8406, 2, "Player %d birthday", i + 1);
            reg(R, o + 0x8416, 1, "Player %d shoe color", i + 1);
            reg(R, o + 0x8418, 1, "Player %d tan", i + 1);
        }
        reg(R, o + p->p_pockets, p->p_pockets_count * 2, "Player %d pockets", i + 1);
        if (ac_is_accf(s)) reg(R, o + 0x1140, 4, "Player %d checksum", i + 1);
    }
    for (int i = 0; i < p->house_count; i++)
        reg(R, ac_soff(s, p->house_start + i * p->house_stride), p->house_stride, "House %d", i + 1);
    int nv = ac_is_gc(s) ? 15 : p->villager_count; /* the GC islanders live in the island data */
    for (int i = 0; i < nv && i < p->villager_count; i++)
        reg(R, ac_soff(s, p->villager_start + i * p->villager_stride), p->villager_stride, "Villager %d", i + 1);
    reg(R, ac_soff(s, p->town_data_offset), p->town_item_count * 2, "Town items");
    reg(R, ac_soff(s, p->acre_data_offset), p->acre_count * 2, "Acres");
    if (p->buried_data_offset) reg(R, ac_soff(s, p->buried_data_offset), p->buried_data_size, "Buried items");
    if (p->nook_items_offset)
        reg(R, ac_soff(s, p->nook_items_offset), p->nook_item_count * p->nook_item_stride, "Nook's stock");
    for (int set = 0; set < ac_pattern_sets(s); set++)
        for (int i = 0; i < ac_pattern_set_count(s, set); i++) {
            size_t len, o = ac_pattern_block(s, set, i, &len);
            reg(R, o, len, "Pattern: %s %d", ac_pattern_set_name(s, set, t, sizeof t), i + 1);
        }
    if (ac_is_accf(s)) {
        reg(R, 0x5EB04, 4, "Buildings checksum");
        reg(R, 0x5EC60, 4, "Town checksum");
        reg(R, 0x73600, 4, "Extended checksum");
        reg(R, 0x20F320, 4, "DLC checksum");
        for (int i = 0; i < DLC_SLOT_COUNT; i++)
            reg(R, 0x20F324 + (size_t)i * DLC_SLOT_SIZE, DLC_SLOT_SIZE, "DLC slot %d", i + 1);
    }
}

static void item_note(size_t off, char *out, size_t n, void *ctx)
{
    const ac_save_t *s = ctx;
    char tmp[64];
    off &= ~(size_t)1; /* item codes are 16-bit, at even offsets */
    const char *nm = ac_item_name(s, ac_u16(s, off), tmp, sizeof tmp);
    if (strncmp(nm, "(unknown", 8)) snprintf(out, n, "u16 as an item: %s", nm);
}

static void inspect(ac_save_t *s, const uint8_t *orig, size_t origlen)
{
    regions_t R = {malloc(700 * sizeof(insp_region_t)), malloc(700 * sizeof(*R.name)), 0, 700};
    if (!R.r || !R.name) {
        free(R.r);
        free(R.name);
        ui_message("Save inspector", "Out of memory.");
        return;
    }
    build_regions(s, &R);
    if (inspector_run("Save inspector", s->data, s->len, orig, origlen, R.r, R.n, item_note, s)) s->modified = true;
    free(R.r);
    free(R.name);
}

void ed_tools(ac_save_t *s, const uint8_t *orig, size_t origlen)
{
    static const char *const m[] = {"Verify checksums", "Slot analyzer", "Convert (e+ <-> Animal Crossing)",
                                    "About this save", "Save inspector (hex)"};
    int cur = 0;
    for (;;) {
        int r = ui_menu("Tools", m, 5, cur);
        if (r < 0) return;
        cur = r;
        if (r == 0) {
            char b[600];
            int n = ac_check_all_crc(s, b, sizeof b);
            ui_message("Checksums", n ? b : "All checksums are valid.");
        } else if (r == 1)
            show_analysis(s);
        else if (r == 2)
            convert(s);
        else if (r == 4)
            inspect(s, orig, origlen);
        else {
            char b[400];
            static const char *const ct[] = {"raw", ".gci", ".gcs", "raw (Nintendont)"};
            snprintf(b, sizeof b, "%s\nContainer: %s\nSize: 0x%X\nSave starts at: 0x%X\nFile: %s", s->prof.display_name,
                     ct[s->container], (unsigned)s->len, s->save_start,
                     s->path[0] ? s->path : "(not saved anywhere yet)");
            ui_message("About this save", b);
        }
    }
}

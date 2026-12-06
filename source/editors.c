/* The editors: the Wii counterparts of ACToolkit (Linux)'s gui/ dialogs, as controller-driven screens. */
#include "editors.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "analyzer.h"
#include "convert.h"
#include "data.h"
#include "files.h"
#include "items.h"
#include "ui.h"

/* ====================================================================== helpers */

static int g_clip = -1;   /* the item copied last, shared by every item list */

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

/* ---- a list of item slots: A pick, 1 empty, 2 copy, + paste, - fill all with the copied item */
typedef struct { const ac_save_t *s; const uint16_t *v; int cols; } slots_t;

static void slot_row(int i, char *out, size_t n, void *ctx)
{
    slots_t *c = ctx;
    char t[40];
    if (c->cols > 1) snprintf(out, n, "%3d (%2d,%2d) %04X %s", i, i % c->cols, i / c->cols, c->v[i], item_str(c->s, c->v[i], t, sizeof t));
    else snprintf(out, n, "%3d  %04X %s", i + 1, c->v[i], item_str(c->s, c->v[i], t, sizeof t));
}

/* True when something changed (v is the caller's working copy). */
static bool edit_slots(ac_save_t *s, const char *title, uint16_t *v, int n, int cols)
{
    slots_t c = { s, v, cols };
    int cur = 0;
    bool changed = false;
    for (;;) {
        u32 key;
        int r = ui_list(title, n, slot_row, &c, cur, "A:Pick 1:Empty 2:Copy +:Paste -:Fill", UI_ONE | UI_TWO | UI_PLUS | UI_MINUS, &key);
        if (r < 0) return changed;
        cur = r;
        if (key & UI_ONE) v[r] = s->prof.empty_item, changed = true;
        else if (key & UI_TWO) g_clip = v[r];
        else if (key & UI_PLUS) { if (g_clip >= 0) v[r] = g_clip, changed = true; }
        else if (key & UI_MINUS) {
            if (g_clip >= 0 && ui_confirm("Fill all", "Put the copied item in every slot of this list?"))
                for (int i = 0; i < n; i++) v[i] = g_clip, changed = true;
        } else {
            int code;
            if (pick_item(s, title, v[r], &code)) v[r] = code, changed = true;
        }
    }
}

typedef struct { ac_save_t *s; int p; } pctx_t;

typedef struct {
    const char *label;
    void (*show)(pctx_t *, char *, size_t);
    void (*edit)(pctx_t *);
    bool (*avail)(const ac_save_t *);
} field_t;

typedef struct { const field_t *f; pctx_t *c; int n; int map[32]; } form_t;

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
    form_t fm = { fields, c, 0, { 0 } };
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

static bool only_accf(const ac_save_t *s) { return ac_is_accf(s); }
static bool has_emotions(const ac_save_t *s) { return s->prof.has_emotions; }

/* ====================================================================== player */

static void sh_name(pctx_t *c, char *o, size_t n) { ac_get_player_name(c->s, c->p, o, n); }
static void ed_name(pctx_t *c)
{
    char old[64], nw[64];
    ac_get_player_name(c->s, c->p, old, sizeof old);
    snprintf(nw, sizeof nw, "%s", old);
    if (!ui_text("Player name", nw, c->s->prof.p_name_max)) return;
    int n = 0;
    if (ac_is_accf(c->s)) n = ac_update_player_name(c->s, c->p, nw);   /* the other copies of the name in the save, found by the old one */
    ac_write_string(c->s, ac_player_offset(c->s, c->p) + c->s->prof.p_name, nw, c->s->prof.p_name_max);   /* the player's own field */
    c->s->modified = true;
    if (n) {
        char m[80];
        snprintf(m, sizeof m, "Name changed (and %d other copies in the save).", n);
        ui_message("Player name", m);
    }
}
static void sh_town(pctx_t *c, char *o, size_t n) { ac_get_town_name(c->s, c->p, o, n); }
static void ed_townname(pctx_t *c)
{
    char nw[64];
    ac_get_town_name(c->s, c->p, nw, sizeof nw);
    if (!ui_text("Town name", nw, c->s->prof.p_name_max)) return;
    int n = 0;
    if (ac_is_accf(c->s)) n = ac_update_town_name(c->s, c->p, nw);   /* the other copies, found by the old name */
    ac_set_town_name(c->s, nw, c->p);   /* every player's own town name field */
    c->s->modified = true;
    if (n) {
        char m[300], at[160] = "";
        for (int i = ac_rename_extra_from(), k = 0; i < ac_rename_count() && k < 10; i++, k++) {
            size_t l = strlen(at);
            snprintf(at + l, sizeof at - l, "%s%X", k ? " " : "", (unsigned)ac_rename_offset(i));
        }
        snprintf(m, sizeof m, "Town name changed (and %d other copies; %d found by the name alone%s%s).", n, ac_rename_count() - ac_rename_extra_from(), at[0] ? ", at " : "", at);
        ui_message("Town name", m);
    }
}
static void sh_wallet(pctx_t *c, char *o, size_t n) { snprintf(o, n, "%u", (unsigned)ac_get_wallet(c->s, c->p)); }
static void ed_wallet(pctx_t *c) { uint32_t v = ac_get_wallet(c->s, c->p); if (ask_u32("Wallet", "Bells on hand", &v, 99999)) ac_set_wallet(c->s, c->p, v); }
static void sh_bank(pctx_t *c, char *o, size_t n) { snprintf(o, n, "%u", (unsigned)ac_get_bank(c->s, c->p)); }
static void ed_bank(pctx_t *c) { uint32_t v = ac_get_bank(c->s, c->p); if (ask_u32("Bank", "Bells in the bank", &v, 999999999)) ac_set_bank(c->s, c->p, v); }
static void sh_debt(pctx_t *c, char *o, size_t n) { snprintf(o, n, "%u", (unsigned)ac_get_debt(c->s, c->p)); }
static void ed_debt(pctx_t *c) { uint32_t v = ac_get_debt(c->s, c->p); if (ask_u32("Debt", "Tom Nook's mortgage", &v, 999999999)) ac_set_debt(c->s, c->p, v); }
static void sh_pts(pctx_t *c, char *o, size_t n) { snprintf(o, n, "%u", (unsigned)ac_get_points(c->s, c->p)); }
static void ed_pts(pctx_t *c) { uint32_t v = ac_get_points(c->s, c->p); if (ask_u32("HRA points", "Happy Room Academy points", &v, 65535)) ac_set_points(c->s, c->p, v); }
static bool has_debt(const ac_save_t *s) { return ac_is_gc(s) && s->prof.p_debt; }
static bool has_points(const ac_save_t *s) { return s->prof.has_points; }

static void sh_face(pctx_t *c, char *o, size_t n) { snprintf(o, n, "%d", ac_get_face(c->s, c->p)); }
static void ed_face(pctx_t *c) { int64_t v = ac_get_face(c->s, c->p); if (ui_number("Face", ac_is_gc(c->s) ? "Face type" : "Face style (0-15)", &v, 0, ac_is_gc(c->s) ? 255 : 15)) ac_set_face(c->s, c->p, v); }
static void sh_hair(pctx_t *c, char *o, size_t n) { snprintf(o, n, "%d", ac_get_hair(c->s, c->p)); }
static void ed_hair(pctx_t *c) { int64_t v = ac_get_hair(c->s, c->p); if (ui_number("Hair", "Hair style (0-25)", &v, 0, 25)) ac_set_hair(c->s, c->p, v); }
static const char *const HAIR_COLORS[] = { "Dark Brown", "Light Brown", "Orange", "Light Blue", "Gold", "Light Green", "Pink", "Black" };
static void sh_hcol(pctx_t *c, char *o, size_t n)
{
    int v = ac_get_hair_color(c->s, c->p);
    if (v >= 0 && v < 8) snprintf(o, n, "%d %s", v, HAIR_COLORS[v]); else snprintf(o, n, "%d", v);
}
static void ed_hcol(pctx_t *c)
{
    int v = ac_get_hair_color(c->s, c->p);
    if (v < 0 || v > 7) v = 0;
    if (ui_choice("Hair color", HAIR_COLORS, 8, &v)) ac_set_hair_color(c->s, c->p, v);
}
static void sh_tan(pctx_t *c, char *o, size_t n) { snprintf(o, n, "%d", ac_get_tan(c->s, c->p)); }
static void ed_tan(pctx_t *c) { int64_t v = ac_get_tan(c->s, c->p); if (ui_number("Skin tone", ac_is_gc(c->s) ? "Tan level" : "Skin tone (0-7)", &v, 0, ac_is_gc(c->s) ? 255 : 7)) ac_set_tan(c->s, c->p, v); }
static void sh_hat(pctx_t *c, char *o, size_t n) { snprintf(o, n, "%d", ac_get_hat(c->s, c->p)); }
static void ed_hat(pctx_t *c) { int64_t v = ac_get_hat(c->s, c->p); if (ui_number("Hat", "Hat (0-7)", &v, 0, 7)) ac_set_hat(c->s, c->p, v); }

/* the names and order of ACToolkit (Linux)'s emotions editor: stored value + 1, 0 = none */
static const char *const EMOTES[] = { "(none)", "Happiness", "Laughter", "Glee", "Sadness", "Surprise", "Outrage",
    "Disbelief", "Sleepiness", "Thought", "Inspiration", "Agreement", "Distress", "Bewilderment", "Coldness", "Shock",
    "Passion", "Delight", "Bashfulness", "Resignation", "Mischief", "Joy", "Scheming", "Anger", "Worry", "Sighing",
    "Amazement", "Giddiness", "Flourish", "Shrunk Funk Shuffle", "Mistaken" };
#define EMOTE_COUNT ((int)(sizeof EMOTES / sizeof EMOTES[0]))
static void sh_emo(pctx_t *c, char *o, size_t n)
{
    int e[4];
    ac_get_emotions(c->s, c->p, e);
    o[0] = 0;
    for (int i = 0; i < 4; i++) {
        size_t l = strlen(o);
        if (e[i] < EMOTE_COUNT) snprintf(o + l, n - l, "%s%s", i ? ", " : "", e[i] ? EMOTES[e[i]] : "-");
        else snprintf(o + l, n - l, "%s%d", i ? ", " : "", e[i]);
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
        int v = e[i] < EMOTE_COUNT ? e[i] : 0;   /* the list can't start past its end */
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
        snprintf(m, sizeof m, "Catalog bits set: %d.\n\nFill the whole catalog (furniture, wallpaper, carpet, paper)?", ac_gc_catalog_total(s, c->p));
        if (ui_confirm("Catalog", m)) ac_fill_gc_catalog(s, c->p);
        if (ui_confirm("Music", "Fill all the K.K. Slider songs too?")) ac_fill_gc_music(s, c->p);
        return;
    }
    static char names[16][48];
    const char *items[16];
    for (int i = 0; i < ac_catalog_range_count; i++) {
        int tot = (ac_catalog_ranges[i].end - ac_catalog_ranges[i].start) / 4 + 1;
        snprintf(names[i], sizeof names[i], "%-10s %3d / %3d", ac_catalog_ranges[i].name, ac_catalog_total(s, c->p, ac_catalog_ranges[i].start, ac_catalog_ranges[i].end), tot);
        items[i] = names[i];
    }
    int n = ac_catalog_range_count;
    snprintf(names[n], sizeof names[n], "Fill the whole catalog");
    items[n] = names[n];
    for (;;) {
        int r = ui_menu("Catalog (A: fill that part)", items, n + 1, 0);
        if (r < 0) return;
        if (r == n) { for (int i = 0; i < n; i++) ac_fill_catalog(s, c->p, ac_catalog_ranges[i].start, ac_catalog_ranges[i].end); }
        else ac_fill_catalog(s, c->p, ac_catalog_ranges[r].start, ac_catalog_ranges[r].end);
        for (int i = 0; i < n; i++) {
            int tot = (ac_catalog_ranges[i].end - ac_catalog_ranges[i].start) / 4 + 1;
            snprintf(names[i], sizeof names[i], "%-10s %3d / %3d", ac_catalog_ranges[i].name, ac_catalog_total(s, c->p, ac_catalog_ranges[i].start, ac_catalog_ranges[i].end), tot);
        }
    }
}

/* ---- patterns: 32x32, 16 colours (ACCF has its own palette, the GC games a palette number) */
/* the pattern's colours: ACCF keeps an RGB565 palette, the GC games only a palette number (a grey ramp stands in) */
static void pattern_rgb(const ac_save_t *s, int p, int slot, uint8_t rgb[16][3])
{
    if (ac_get_pattern_palette_rgb(s, p, slot, rgb) > 0) return;
    for (int i = 0; i < 16; i++) rgb[i][0] = rgb[i][1] = rgb[i][2] = i * 17;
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
        for (int i = 0; i <= 32; i += 8) {   /* guide lines every 8 pixels */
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
        for (int i = 0; i < 16; i++) {   /* palette: click a colour */
            int bx = sx + (i % 4) * 42, by = y0 + (i / 4) * 42;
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
        if (k & (UI_PLUS | UI_TWO)) color = (color + 1) & 15;
        if (k & (UI_MINUS | UI_ONE)) color = (color + 15) & 15;
        if (!ptr && ((k & UI_A) || ((ui_held() & UI_A) && (k & UI_ANY_DIR)))) px[cy][cx] = color;
        if (done || (k & UI_B)) break;
    }
    if (memcmp(orig, px, sizeof px)) ac_set_pattern_pixels(s, p, slot, px);   /* only viewing leaves the save untouched */
}

static void pattern_rename(pctx_t *c, int slot)
{
    char t[64];
    ac_get_pattern_title(c->s, c->p, slot, t, sizeof t);
    if (ui_text("Pattern title", t, ac_is_gc(c->s) && c->s->prof.pat_title_size ? c->s->prof.pat_title_size : 16))
        ac_set_pattern_title(c->s, c->p, slot, t);
}

/* The pattern viewer of the Linux version: every slot as a thumbnail, the chosen one large with its title, creator
 * and palette. */
static void ed_patterns(pctx_t *c)
{
    ac_save_t *s = c->s;
    int count = s->prof.pattern_count ? s->prof.pattern_count : 8, cur = 0;
    if (count > 8) count = 8;
    static uint8_t px[8][32][32], rgb[8][16][3];
    bool ok[8];
    bool reload = true;
    const int tx = 24, ty = 60, tstep = 76, dx = 196, dy = 60, big = 6, ix = dx + 32 * big + 16;
    for (;;) {
        if (reload) {
            for (int i = 0; i < count; i++) {
                ok[i] = ac_get_pattern_pixels(s, c->p, i, px[i]);
                pattern_rgb(s, c->p, i, rgb[i]);
            }
            reload = false;
        }
        u32 k = ui_begin();
        k |= ui_page("Patterns", "A: Draw  1: Rename  B: Back");
        for (int i = 0; i < count; i++) {
            int x = tx + (i % 2) * tstep, y = ty + (i / 2) * tstep;
            if (ok[i]) draw_pattern((const uint8_t (*)[32])px[i], (const uint8_t (*)[3])rgb[i], x, y, 2);
            else ui_fill(x, y, 64, 64, 34, 34, 34);
            bool sel = i == cur;
            ui_box(x - 2, y - 2, 68, 68, sel ? 255 : 90, sel ? 216 : 100, sel ? 96 : 130);
            if (sel) ui_box(x - 3, y - 3, 70, 70, 255, 216, 96);
            if (ui_pointer_in(x, y, 64, 64) && (k & UI_A)) { cur = i; k &= ~UI_A; }
        }
        ui_fill(dx - 1, dy - 1, 32 * big + 2, 32 * big + 2, 85, 85, 85);
        if (ok[cur]) draw_pattern((const uint8_t (*)[32])px[cur], (const uint8_t (*)[3])rgb[cur], dx, dy, big);
        char t[64], cr[64], a[64];
        ac_get_pattern_title(s, c->p, cur, t, sizeof t);
        ac_get_pattern_creator(s, c->p, cur, cr, sizeof cr);
        ui_label(ix, dy, 15, 0x96A2BCFF, "Pattern %d", cur + 1);
        ui_ascii(a, sizeof a, t[0] ? t : "(no title)");
        ui_label(ix, dy + 22, 17, 0xECF0F8FF, "%s", a);
        ui_label(ix, dy + 52, 15, 0x96A2BCFF, "Creator");
        ui_ascii(a, sizeof a, cr[0] ? cr : "-");
        ui_label(ix, dy + 72, 17, 0xECF0F8FF, "%s", a);
        if (ac_is_gc(s)) ui_label(ix, dy + 102, 15, 0x96A2BCFF, "Palette %d", ac_get_pattern_palette_index(s, c->p, cur));
        else ui_label(ix, dy + 102, 15, 0x96A2BCFF, "Palette");
        for (int i = 0; i < 16; i++) {
            int bx = ix + (i % 8) * 24, by = dy + 124 + (i / 8) * 24;
            ui_fill(bx, by, 20, 20, rgb[cur][i][0], rgb[cur][i][1], rgb[cur][i][2]);
            ui_box(bx - 1, by - 1, 22, 22, 136, 136, 136);
        }
        bool draw = ui_button(dx, dy + 32 * big + 14, 120, 36, "Draw");
        bool ren = ui_button(dx + 132, dy + 32 * big + 14, 120, 36, "Rename");
        ui_end();
        if (k & UI_UP) cur = (cur + count - 2) % count;
        if (k & UI_DOWN) cur = (cur + 2) % count;
        if (k & (UI_LEFT | UI_RIGHT)) cur ^= 1;
        if (cur >= count) cur = count - 1;
        if (k & UI_B) return;
        if (ren || (k & UI_ONE)) pattern_rename(c, cur);
        else if (draw || ((k & UI_A) && !ui_pointer(NULL, NULL))) { ed_pattern_edit(s, c->p, cur); reload = true; }
    }
}

static void letter_row(int i, char *out, size_t n, void *ctx)
{
    pctx_t *c = ctx;
    char snd[64], t[40];
    ac_get_letter_sender(c->s, c->p, i, snd, sizeof snd);
    if (ac_letter_empty(c->s, c->p, i)) snprintf(out, n, "%d  (empty)", i + 1);
    else snprintf(out, n, "%d  from %-16.16s  %s", i + 1, snd, ac_get_letter_item(c->s, c->p, i) == 0xFFF1 ? "" : item_str(c->s, ac_get_letter_item(c->s, c->p, i), t, sizeof t));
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

static void ed_encyc(pctx_t *c)
{
    if (ui_confirm("Encyclopedia", "Mark every fish and insect as caught for this player?")) ac_fill_encyclopedia(c->s, c->p);
}

static const field_t PLAYER_FIELDS[] = {
    { "Name", sh_name, ed_name, NULL }, { "Town name", sh_town, ed_townname, NULL },
    { "Wallet", sh_wallet, ed_wallet, NULL }, { "Bank", sh_bank, ed_bank, NULL },
    { "Debt (mortgage)", sh_debt, ed_debt, has_debt }, { "HRA points", sh_pts, ed_pts, has_points },
    { "Face", sh_face, ed_face, NULL }, { "Hair style", sh_hair, ed_hair, only_accf },
    { "Hair color", sh_hcol, ed_hcol, only_accf }, { "Skin tone", sh_tan, ed_tan, NULL },
    { "Hat", sh_hat, ed_hat, only_accf }, { "Emotions", sh_emo, ed_emo, has_emotions },
    { "Pockets", NULL, ed_pockets, NULL }, { "Drawers", NULL, ed_drawers, only_accf },
    { "Catalog / music", NULL, ed_catalog, NULL }, { "Patterns", NULL, ed_patterns, NULL },
    { "Mail", NULL, ed_letters, only_accf }, { "Encyclopedia", NULL, ed_encyc, only_accf },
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
        if (!ac_player_exists(s, r) && !ui_confirm("Empty slot", "There's no player in this slot. Edit it anyway?")) continue;
        pctx_t c = { s, r };
        char t[64];
        snprintf(t, sizeof t, "Player %d", r + 1);
        run_form(t, PLAYER_FIELDS, sizeof PLAYER_FIELDS / sizeof PLAYER_FIELDS[0], &c);
    }
}

/* ====================================================================== town */

static const char *const NOOK_ACCF[] = { "Nook's Cranny", "Nook 'n' Go", "Nookway", "Nookington's" };
static const char *const GRASS[] = { "Style 1", "Style 2", "Style 3" };   /* the grass shape, as the Linux menu names it */
static const char *const GATES[] = { "Stone", "Wood", "Brick" };

static void sh_island(pctx_t *c, char *o, size_t n) { ac_get_island_name(c->s, o, n); }
static void ed_island(pctx_t *c)
{
    char b[64];
    ac_get_island_name(c->s, b, sizeof b);
    if (ui_text("Island name", b, c->s->prof.island_name_max)) ac_set_island_name(c->s, b);
}
static bool has_island(const ac_save_t *s) { return s->prof.has_island; }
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
static void sh_grass(pctx_t *c, char *o, size_t n) { int v = ac_get_grass_style(c->s); snprintf(o, n, "%s", v >= 0 && v < 3 ? GRASS[v] : "?"); }
static void ed_grass(pctx_t *c)
{
    int v = ac_get_grass_style(c->s);
    if (v < 0 || v > 2) v = 0;
    if (ui_choice("Grass style", GRASS, 3, &v)) ac_set_grass_style(c->s, v);
}
static void sh_gate(pctx_t *c, char *o, size_t n) { int v = ac_get_gate_style(c->s); snprintf(o, n, "%s", v >= 0 && v < 3 ? GATES[v] : "?"); }
static void ed_gate(pctx_t *c)
{
    int v = ac_get_gate_style(c->s);
    if (v < 0 || v > 2) v = 0;
    if (ui_choice("Gate style", GATES, 3, &v)) ac_set_gate_style(c->s, v);
}
static void sh_don(pctx_t *c, char *o, size_t n) { snprintf(o, n, "%u", (unsigned)ac_get_donation(c->s)); }
static void ed_don(pctx_t *c) { uint32_t v = ac_get_donation(c->s); if (ask_u32("Donations", "Bells donated to the town", &v, 0xFFFFFFFF)) ac_set_donation(c->s, v); }
static void ed_soldout(pctx_t *c) { ac_clear_sold_out_flags(c->s); ui_message("Nook's store", "Sold-out flags cleared."); }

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
typedef struct { int idx[1024]; int n; } acres_t;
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
    for (int i = 0; i < a.n; i++) if (accf_items[a.idx[i]].code == *v) start = i;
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
        int r = ui_list("Acres", c->s->prof.acre_count, acre_row, c->s, cur, "A: Edit code  B: Back", 0, NULL);
        if (r < 0) return;
        cur = r;
        uint32_t v = ac_acre(c->s, r);
        if (ac_is_accf(c->s) ? pick_acre(&v) : ui_hex("Acre", "Acre ID", &v, 4)) ac_set_acre(c->s, r, v);
    }
}

/* coordinates are stored as map tile + 0x10, (0, 0) meaning none: shown and edited as map tiles like the Linux editor */
#define BLD_OFF 0x10
typedef struct { ac_save_t *s; bool signs; } bld_t;
static void bld_get(const bld_t *b, int i, int *x, int *y)
{
    if (b->signs) ac_get_sign(b->s, i, x, y); else ac_get_building(b->s, i, x, y);
}
static void bld_row(int i, char *out, size_t n, void *ctx)
{
    bld_t *b = ctx;
    int x, y;
    char nm[32];
    bld_get(b, i, &x, &y);
    if (b->signs) snprintf(nm, sizeof nm, "Sign %d", i); else snprintf(nm, sizeof nm, "%s", ac_building_names[i]);
    if (x || y) snprintf(out, n, "%-24s (%2d,%2d)", nm, x >= BLD_OFF ? x - BLD_OFF : 0, y >= BLD_OFF ? y - BLD_OFF : 0);
    else snprintf(out, n, "%-24s  none", nm);
}
static void ed_buildings_common(pctx_t *c, bool signs)
{
    bld_t b = { c->s, signs };
    int cur = 0;
    for (;;) {
        u32 key;
        int r = ui_list(signs ? "Signs" : "Buildings", signs ? AC_SIGN_COUNT : AC_BUILDING_COUNT, bld_row, &b, cur,
                        "A: Move  1: Remove  B: Back", UI_ONE, &key);
        if (r < 0) return;
        cur = r;
        int x, y;
        if (key & UI_ONE) x = y = 0;
        else {
            bld_get(&b, r, &x, &y);
            int64_t nx = x >= BLD_OFF ? x - BLD_OFF : 0, ny = y >= BLD_OFF ? y - BLD_OFF : 0;
            if (!ui_number("X position", "Map tile X (0-79)", &nx, 0, 79)) continue;
            if (!ui_number("Y position", "Map tile Y (0-79)", &ny, 0, 79)) continue;
            x = nx + BLD_OFF, y = ny + BLD_OFF;
        }
        if (signs) ac_set_sign(c->s, r, x, y); else ac_set_building(c->s, r, x, y);
    }
}
static void ed_buildings(pctx_t *c) { ed_buildings_common(c, false); }
static void ed_signs(pctx_t *c) { ed_buildings_common(c, true); }

/* ---- the town map: colours by kind of item, drawn straight into the framebuffer */
typedef struct { uint8_t r, g, b; } rgb_t;

static rgb_t accf_color(int code)
{
    if (code == 0xFFF1) return (rgb_t){ 255, 255, 255 };
    if (code >= 0x0001 && code <= 0x0056) return (rgb_t){ 0, 255, 0 };
    if ((code >= 0x0057 && code <= 0x005A) || (code >= 0x00DE && code <= 0x00E1)) return (rgb_t){ 206, 134, 0 };
    if (code >= 0x005B && code <= 0x0073) return (rgb_t){ 0, 0, 0 };
    if (code >= 0x0074 && code <= 0x0093) return (rgb_t){ 255, 221, 170 };
    if (code >= 0x009E && code <= 0x00BD) return (rgb_t){ 255, 51, 153 };
    if (code >= 0x00BE && code <= 0x00DD) return (rgb_t){ 153, 102, 204 };
    if ((code >= 0x9000 && code <= 0xB2E4) || (code >= 0xCE80 && code <= 0xCF54)) return (rgb_t){ 255, 255, 0 };
    if (code >= 0xB2E5 && code <= 0xCE50) return (rgb_t){ 0, 255, 255 };
    return (rgb_t){ 128, 5, 23 };
}

static rgb_t gc_color(int code)
{
    if (code == 0) return (rgb_t){ 76, 196, 80 };
    if (code == 0xFFFF) return (rgb_t){ 100, 180, 240 };
    if (code == 0xFF00) return (rgb_t){ 80, 150, 220 };
    if (code <= 0x0003) return (rgb_t){ 76, 196, 80 };
    if (code <= 0x001F) return (rgb_t){ 20, 120, 20 };
    if (code <= 0x005D) return (rgb_t){ 120, 100, 70 };
    if (code <= 0x0067) return (rgb_t){ 60, 160, 50 };
    if (code <= 0x0077) return (rgb_t){ 255, 105, 180 };
    if (code <= 0x0084) return (rgb_t){ 80, 80, 80 };
    if (code <= 0x009F) return (rgb_t){ 120, 100, 70 };
    if (code <= 0x07FF) return (rgb_t){ 76, 196, 80 };
    if (code <= 0x0FFF) return (rgb_t){ 140, 115, 70 };
    if (code <= 0x1FFF) return (rgb_t){ 60, 140, 130 };
    if (code <= 0x2FFF) return (rgb_t){ 160, 140, 50 };
    if (code <= 0x3FFF) return (rgb_t){ 60, 140, 130 };
    if (code <= 0x9FFF) return (rgb_t){ 140, 115, 70 };
    if (code <= 0xFEFF) return (rgb_t){ 50, 50, 50 };
    return (rgb_t){ 100, 180, 240 };
}

/* ACCF: one 80x80 grid. GC: 5 x 6 acres of 16x16, stored acre after acre. */
static int tile_index(const ac_save_t *s, int x, int y)
{
    if (ac_is_accf(s)) return y * 80 + x;
    return ((y / 16) * 5 + x / 16) * 256 + (y % 16) * 16 + (x % 16);
}

enum { LAYER_ITEMS, LAYER_GRASS, LAYER_BURIED, LAYERS };

static void tile_draw(const ac_save_t *s, int x, int y, int layer, int ox, int oy, int cell)
{
    int idx = tile_index(s, x, y), px = ox + x * cell, py = oy + y * cell;
    rgb_t c;
    if (layer == LAYER_GRASS && !ac_is_gc(s)) {
        int g = ac_get_grass(s, idx);   /* 0 dead (brown) .. 255 full (green), as the Linux grass editor */
        c = (rgb_t){ 150 - g * 110 / 255, 100 + g * 100 / 255, 40 };
    } else if (layer == LAYER_BURIED && !ac_is_gc(s)) {
        int acre = ac_is_accf(s) ? (y / 16) * 5 + x / 16 : 0;
        c = ac_is_buried(s, x, y % 16, acre) ? (rgb_t){ 255, 140, 0 } : (rgb_t){ 40, 40, 40 };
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
    return c == 0xFFF1 || (c >= 0x0001 && c <= 0x00E1 && !(c >= 0x0094 && c <= 0x009D)) || (c >= 0x9000 && c <= 0xB2E4) ||
           (c >= 0xB2E5 && c <= 0xCE50) || (c >= 0xCE80 && c <= 0xCF54);
}
static bool paint_ok(const ac_save_t *s, int idx, uint32_t brush)
{
    return ac_is_gc(s) || (accf_plain(ac_town_item(s, idx)) && accf_plain(brush));
}

static void ed_townmap(pctx_t *c)
{
    ac_save_t *s = c->s;
    const int W = 80, H = ac_is_accf(s) ? 80 : 96, cell = ac_is_accf(s) ? 5 : 4, ox = 12, oy = 42;
    const int rx = ox + W * cell + 16, rw = ui_screen_w() - rx - 12;
    int cx = 0, cy = 0, layer = LAYER_ITEMS;
    int brush = s->prof.empty_item, grass = 255;
    static const char *const LN[] = { "Items", "Grass wear", "Buried" };
    for (;;) {
        u32 k = ui_begin();
        k |= ui_page("Town map", "A: Paint  2: Grab  +: Brush  1: Layer  B: Back");
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) tile_draw(s, x, y, layer, ox, oy, cell);
        for (int a = 0; a <= W; a += 16) ui_fill(ox + a * cell, oy, 1, H * cell, 90, 90, 110);   /* acre borders */
        for (int a = 0; a <= H; a += 16) ui_fill(ox, oy + a * cell, W * cell, 1, 90, 90, 110);
        int hx, hy;
        bool ptr = ui_pointer(&hx, &hy), onmap = ptr && hx >= ox && hx < ox + W * cell && hy >= oy && hy < oy + H * cell;
        if (onmap) { cx = (hx - ox) / cell; cy = (hy - oy) / cell; }
        ui_box(ox + cx * cell - 1, oy + cy * cell - 1, cell + 2, cell + 2, 255, 40, 40);
        char t[48];
        int code = ac_town_item(s, tile_index(s, cx, cy));
        ui_label(rx, 52, 17, 0xFFD860FF, "(%d, %d)", cx, cy);
        ui_label(rx, 76, 15, 0x96A2BCFF, "%s layer", LN[layer]);
        ui_label(rx, 100, 15, 0xECF0F8FF, "%04X", code);
        ui_label(rx, 118, 15, 0xECF0F8FF, "%.24s", item_str(s, code, t, sizeof t));
        bool gl = layer == LAYER_GRASS && !ac_is_gc(s);
        if (gl) {
            ui_label(rx, 118, 15, 0xECF0F8FF, "Grass %d", ac_get_grass(s, tile_index(s, cx, cy)));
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
        bool bk = ui_button(rx, gl ? 392 : 366, rw, 34, "Back");
        ui_end();
        bool a_press = (k & UI_A) && (!ptr || onmap);
        bool a = a_press || (ui_pointer_down() && onmap) || ((ui_held() & UI_A) && (k & UI_ANY_DIR));
        if (k & UI_UP) cy = cy > 0 ? cy - 1 : cy;
        if (k & UI_DOWN) cy = cy < H - 1 ? cy + 1 : cy;
        if (k & UI_LEFT) cx = cx > 0 ? cx - 1 : cx;
        if (k & UI_RIGHT) cx = cx < W - 1 ? cx + 1 : cx;
        if (bk || (k & UI_B)) return;
        if ((k & UI_ONE) || bl) { layer = (layer + 1) % LAYERS; if (ac_is_gc(s)) layer = LAYER_ITEMS; }
        if ((k & UI_TWO) || bg) {
            if (gl) grass = ac_get_grass(s, tile_index(s, cx, cy));
            else brush = ac_town_item(s, tile_index(s, cx, cy));
        }
        if ((k & UI_PLUS) || bb) {
            int it;
            int64_t g = grass;
            if (gl) { if (ui_number("Grass", "Grass health (0 dead, 255 full)", &g, 0, 255)) grass = g; }
            else if (pick_item(s, "Brush item", brush, &it)) brush = it;
        }
        if (bf) {
            static const char *const ALL[] = { "Restore all (255)", "Remove all (0)" };
            int r = ui_menu("All grass tiles", ALL, 2, 0);
            if (r >= 0)
                for (int i = 0; i < s->prof.grass_data_size; i++) ac_set_grass(s, i, r ? 0 : 255);
        }
        if (a && gl) ac_set_grass(s, tile_index(s, cx, cy), grass);
        else if (a && layer == LAYER_BURIED && !ac_is_gc(s)) {
            if (a_press) ac_toggle_buried(s, cx, cy % 16, ac_is_accf(s) ? (cy / 16) * 5 + cx / 16 : 0);
        } else if (a && layer == LAYER_ITEMS) {
            int ti = tile_index(s, cx, cy);
            if (paint_ok(s, ti, brush)) ac_set_town_item(s, ti, brush);
        }
    }
}

static void sh_shoplevel(pctx_t *c, char *o, size_t n) { snprintf(o, n, "%d", ac_get_nook_style(c->s)); }
static void ed_shoplevel(pctx_t *c) { int64_t v = ac_get_nook_style(c->s); if (ui_number("Shop level", "Nook's shop level (0-3)", &v, 0, 3)) ac_set_nook_style(c->s, v); }
static bool only_gc(const ac_save_t *s) { return ac_is_gc(s); }

static const field_t TOWN_FIELDS[] = {
    { "Island name", sh_island, ed_island, has_island },
    { "Nook's store style", sh_nook, ed_nook, only_accf },
    { "Nook's shop level", sh_shoplevel, ed_shoplevel, only_gc },
    { "Grass style", sh_grass, ed_grass, NULL }, { "Gate style", sh_gate, ed_gate, only_accf },
    { "Donations", sh_don, ed_don, only_accf }, { "Clear sold-out flags", NULL, ed_soldout, only_accf },
    { "Town map", NULL, ed_townmap, NULL }, { "Acres", NULL, ed_acres, NULL },
    { "Buildings", NULL, ed_buildings, only_accf }, { "Signs", NULL, ed_signs, only_accf },
};

void ed_town(ac_save_t *s)
{
    pctx_t c = { s, 0 };
    run_form("Town", TOWN_FIELDS, sizeof TOWN_FIELDS / sizeof TOWN_FIELDS[0], &c);
}

/* ====================================================================== storage */

typedef struct { const char *name; int (*get)(const ac_save_t *, uint16_t *); void (*set)(ac_save_t *, const uint16_t *, int); } store_t;

static void ed_store_one(ac_save_t *s, const char *name, int (*get)(const ac_save_t *, uint16_t *), void (*set)(ac_save_t *, const uint16_t *, int), int cols)
{
    uint16_t v[64];
    int n = get(s, v);
    if (n > 0 && edit_slots(s, name, v, n, cols)) set(s, v, n);
    else if (n <= 0) ui_message(name, "This game doesn't have that.");
}

void ed_storage(ac_save_t *s)
{
    static const char *const items[] = { "Lost & Found", "Recycle bin", "Nook's store items" };
    int cur = 0;
    for (;;) {
        int r = ui_menu("Shops and storage", items, 3, cur);
        if (r < 0) return;
        cur = r;
        if (r == 0) ed_store_one(s, ac_is_gc(s) ? "Police station lost & found" : "Lost & Found", ac_get_lost_found, ac_set_lost_found, 1);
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
    if (!s->prof.house_start) { ui_message("Houses", "This game has no houses."); return; }
    int cur = 0;
    for (;;) {
        int h = ui_list("Houses", s->prof.house_count, house_row, s, cur, "A: Open  B: Back", 0, NULL);
        if (h < 0) return;
        cur = h;
        static char names[6][24];
        const char *rooms[6];
        for (int r = 0; r < s->prof.room_count && r < 6; r++) {
            if (ac_is_accf(s)) snprintf(names[r], sizeof names[r], "Floor %d %c", r / 2 + 1, 'A' + r % 2);
            else snprintf(names[r], sizeof names[r], "%s", r == 0 ? "Entry room" : r == 1 ? "Second floor" : "Basement");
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

typedef struct { ac_save_t *s; } vctx_t;

static void vill_row(int i, char *out, size_t n, void *ctx)
{
    ac_save_t *s = ctx;
    char t[40];
    int id = ac_get_resident_id(s, i);
    snprintf(out, n, "Slot %2d  %04X  %s", i + 1, id, ac_npc_name(s, id, t, sizeof t));
}

static const uint8_t *pack_entry(const uint8_t *pack, size_t len, int id)
{
    size_t off = 32 + (size_t)id * 408;
    return pack && off + 408 <= len ? pack + off : NULL;
}

static void edit_item_field(ac_save_t *s, int slot, int field, const char *title)
{
    if (ac_get_villager_item(s, slot, field) < 0) { ui_message(title, "This game doesn't store that."); return; }
    int v;
    if (field == 4) {
        uint32_t x = ac_get_villager_item(s, slot, field);
        if (ui_hex(title, "K.K. song item code", &x, 4)) ac_set_villager_item(s, slot, field, x);
    } else if (pick_item(s, title, ac_get_villager_item(s, slot, field), &v)) ac_set_villager_item(s, slot, field, v);
}

static void villager_menu(ac_save_t *s, int slot, const uint8_t *pack, size_t packlen)
{
    static const char *const PERS[] = { "Lazy", "Jock", "Cranky", "Normal", "Peppy", "Snooty" };
    for (;;) {
        char t[40], cp[64], line[6][96];
        int id = ac_get_resident_id(s, slot);
        ac_get_villager_catchphrase(s, slot, cp, sizeof cp);
        snprintf(line[0], sizeof line[0], "Villager: %04X %s", id, ac_npc_name(s, id, t, sizeof t));
        snprintf(line[1], sizeof line[1], "Catchphrase: %s", cp);
        snprintf(line[2], sizeof line[2], "Personality: %s", ac_get_villager_personality(s, slot) < 6 ? PERS[ac_get_villager_personality(s, slot)] : "?");
        const char *m[10];
        int n = 0;
        m[n++] = line[0];
        m[n++] = line[1];
        m[n++] = line[2];
        m[n++] = "Shirt";
        if (ac_supports_villager_room(s)) { m[n++] = "Umbrella"; m[n++] = "Wallpaper"; m[n++] = "Flooring"; m[n++] = "K.K. song"; m[n++] = "Furniture"; }
        char title[40];
        snprintf(title, sizeof title, "Villager slot %d", slot + 1);
        int r = ui_menu(title, m, n, 0);
        if (r < 0) return;
        if (r == 0) {
            int nid;
            if (!pick_npc(s, id, &nid)) continue;
            bool real = nid != 0xFFFF && ac_is_accf(s);
            if (real && !pack_entry(pack, packlen, nid)) pack_ask(&pack, &packlen);
            const uint8_t *pe = real ? pack_entry(pack, packlen, nid) : NULL;
            if (pe) {
                ac_write_villager_template(s, slot, nid, pe, 408);   /* names, catchphrases, outfit, species, personality */
                if (!ac_write_villager_model(s, slot, villager_model(nid)))
                    ui_message("Villager data", "Written, but there's no model for this villager id, so they may still look like the old resident.");
            }
            else {
                ac_set_resident_id(s, slot, nid);
                if (real) ui_message("Villager data", "Only the villager ID was written, and the game ignores that on its own. Put pack.bin in ACToolkit/ on the SD card (or load it from the main menu) and replace the villager again.");
            }
        } else if (r == 1) {
            ui_text("Catchphrase", cp, ac_is_gc(s) ? s->prof.v_catchphrase_max : 10) ? ac_set_villager_catchphrase(s, slot, cp) : (void)0;
        } else if (r == 2) {
            int v = ac_get_villager_personality(s, slot);
            if (ui_choice("Personality", PERS, 6, &v)) ac_set_villager_personality(s, slot, v);
        } else if (r == 3) edit_item_field(s, slot, 0, "Shirt");
        else if (r == 4) edit_item_field(s, slot, 1, "Umbrella");
        else if (r == 5) edit_item_field(s, slot, 2, "Wallpaper");
        else if (r == 6) edit_item_field(s, slot, 3, "Flooring");
        else if (r == 7) edit_item_field(s, slot, 4, "K.K. song");
        else if (r == 8) {
            uint16_t v[11];
            if (ac_get_villager_furniture(s, slot, v) && edit_slots(s, "Villager furniture", v, 11, 1)) ac_set_villager_furniture(s, slot, v);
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

/* ====================================================================== stalk market */

static const char *const TREND[] = { "Decreasing", "Random", "Small spike", "Large spike", "Deluxe 5" };
static const char *const DAYS[] = { "Mon AM", "Mon PM", "Tue AM", "Tue PM", "Wed AM", "Wed PM", "Thu AM", "Thu PM", "Fri AM", "Fri PM", "Sat AM", "Sat PM", "(14)", "(15)" };
static const char *const DAYS_GC[] = { "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };

static void stalk_row(int i, char *out, size_t n, void *ctx)
{
    ac_save_t *s = ctx;
    uint32_t v[16];
    ac_get_turnip_sell(s, v);
    if (i == 0) snprintf(out, n, "Joan's buy price (Sunday): %u", (unsigned)ac_get_turnip_buy(s));
    else if (i <= s->prof.stalk_sell_count) snprintf(out, n, "Sell %-9s %u", ac_is_gc(s) ? DAYS_GC[i - 1] : DAYS[i - 1], (unsigned)v[i - 1]);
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
            if (ask_u32("Buy price", "Joan's price per turnip", &v, ac_is_gc(s) ? 65535 : 0xFFFFFFFF)) ac_set_turnip_buy(s, v);
        } else if (r <= nsell) {
            uint32_t v[16];
            ac_get_turnip_sell(s, v);
            if (ask_u32("Sell price", "Nook's price per turnip", &v[r - 1], ac_is_gc(s) ? 65535 : 0xFFFFFFFF)) ac_set_turnip_sell(s, v, nsell);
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
    if (ac_is_gc(s)) { ui_message("Collections", "The museum and encyclopedia editors are for City Folk saves. The catalog and K.K. songs are under each player."); return; }
    static const char *const names[] = { "Fossils", "Fish", "Insects", "Art" };
    int cur = 0;
    for (;;) {
        char l[MUSEUM_KINDS + 4][64];
        const char *m[MUSEUM_KINDS + 4];
        for (int k = 0; k < MUSEUM_KINDS; k++) {
            uint8_t v[64];
            int n = ac_get_museum(s, k, v), have = 0;
            for (int i = 0; i < n; i++) have += v[i] != 0;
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
            if (r == MUSEUM_KINDS) ac_fill_museum(s, p); else ac_fill_encyclopedia(s, p);
        } else if (r == MUSEUM_KINDS + 1) {
            if (ui_confirm("Museum", "Remove every donation?")) ac_clear_museum(s);
        }
    }
}

/* ====================================================================== DLC */

static void dlc_row(int i, char *out, size_t n, void *ctx)
{
    ac_save_t *s = ctx;
    if (!ac_dlc_valid(s, i)) { snprintf(out, n, "%3d  (empty)", i); return; }
    char nm[64];
    ac_dlc_name(s, i, 1, nm, sizeof nm);
    snprintf(out, n, "%3d  %04X  %-18.18s %u bells", i, ac_dlc_item_code(s, i), nm, (unsigned)ac_dlc_price(s, i));
}

static void dlc_edit(ac_save_t *s, int slot)
{
    static const char *const m[] = { "Price", "Name (all languages)", "Clone to an empty slot", "Clear this slot" };
    char nm[64];
    for (;;) {
        int r = ui_menu("DLC item", m, 4, 0);
        if (r < 0) return;
        if (r == 0) { uint32_t v = ac_dlc_price(s, slot); if (ask_u32("Price", "Price in bells", &v, 0xFFFFFFFF)) ac_set_dlc_price(s, slot, v); }
        if (r == 1) {
            ac_dlc_name(s, slot, 1, nm, sizeof nm);
            if (ui_text("DLC name", nm, 16)) for (int l = 0; l < 10; l++) ac_set_dlc_name(s, slot, l, nm);
        }
        if (r == 2) {
            int d = ac_find_empty_dlc_slot(s);
            if (d < 0) ui_message("Clone", "All 256 slots are used.");
            else ac_clone_dlc_slot(s, slot, d);
        }
        if (r == 3 && ui_confirm("Clear", "Empty this DLC slot?")) { ac_clear_dlc_slot(s, slot); return; }
    }
}

void ed_dlc(ac_save_t *s)
{
    if (!s->prof.has_dlc) { ui_message("DLC", "Only City Folk saves have downloadable content."); return; }
    int cur = 0;
    for (;;) {
        u32 key;
        char hint[100];
        snprintf(hint, sizeof hint, "A:Edit 1:Import .bin 2:New +:Catalog (%d used)", ac_dlc_count(s));
        int r = ui_list("Downloadable content", DLC_SLOT_COUNT, dlc_row, s, cur, hint, UI_ONE | UI_TWO | UI_PLUS, &key);
        if (r < 0) return;
        cur = r;
        if (key & UI_ONE) {
            char path[320];
            if (!browse_file("Pick a DLC .bin", path, sizeof path)) continue;
            size_t len;
            uint8_t *b = read_whole(path, &len);
            int slot = ac_dlc_valid(s, r) ? ac_find_empty_dlc_slot(s) : r;
            if (!b || slot < 0 || !ac_import_dlc(s, slot, b, len)) ui_message("Import", "That isn't a usable BITM file, or no slot is free.");
            free(b);
        } else if (key & UI_TWO) {
            int slot = ac_dlc_valid(s, r) ? ac_find_empty_dlc_slot(s) : r;
            char nm[40] = "New item";
            int64_t id = 0, price = 0;
            if (slot < 0 || !ui_text("New DLC item name", nm, 16)) continue;
            if (!ui_number("Base item ID", "Item code = id * 4 + 0x9000", &id, 0, 0xFFFF)) continue;
            if (!ui_number("Price", "Price in bells", &price, 0, 999999)) continue;
            int tpl = -1;
            for (int i = 0; i < DLC_SLOT_COUNT; i++) if (ac_dlc_valid(s, i)) { tpl = i; break; }
            ac_create_dlc_entry(s, slot, nm, id, price, 0, 0, 16, tpl);
        } else if (key & UI_PLUS) {
            int tot = 0;
            for (int p = 0; p < 4; p++) if (ac_player_exists(s, p)) tot += ac_patch_catalog_for_dlc(s, p);
            char m[64];
            snprintf(m, sizeof m, "Marked %d catalog entries for the players.", tot);
            ui_message("Catalog", m);
        } else if (ac_dlc_valid(s, r)) dlc_edit(s, r);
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
        o += snprintf(page + o, sizeof page - o, "%-22s %5d / %-5d %3d%%\n", a.global[i].name, a.global[i].used, a.global[i].total, a.global[i].total ? a.global[i].used * 100 / a.global[i].total : 0);
    ui_message("Slot analyzer", page);
    for (int p = 0; p < a.nplayers; p++) {
        o = snprintf(page, sizeof page, "%s\n\n", a.players[p].name);
        for (int i = 0; i < a.players[p].ncat && o < sizeof page - 80; i++)
            o += snprintf(page + o, sizeof page - o, "%-22s %5d / %-5d %3d%%\n", a.players[p].cat[i].name, a.players[p].cat[i].used, a.players[p].cat[i].total,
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
    if (ac_is_eplus(s)) ok = ac_convert_eplus_to_gafe(s, &d), name = "gafe";
    else if (s->game_type == GT_GC_VANILLA || s->game_type == GT_GC_DELUXE) ok = ac_convert_gafe_to_eplus(s, &d), name = "eplus";
    else { ui_message("Convert", "Only the GameCube games convert (e+ <-> Animal Crossing)."); return; }
    if (!ok) { ui_message("Convert", "The conversion failed."); return; }
    char dir[200], path[260];
    if (!sd_dir(dir, sizeof dir)) { ui_message("Convert", "No SD card or USB drive to write the converted save to."); ac_free(&d); return; }
    snprintf(path, sizeof path, "%s/converted-%s.gci", dir, name);
    if (ac_save(&d, path)) {
        char m[300];
        snprintf(m, sizeof m, "Converted save written to\n%s\n\nIt is a .gci: copy it to a memory card with your usual tool.", path);
        ui_message("Convert", m);
    } else ui_message("Convert", "Couldn't write the converted save.");
    ac_free(&d);
}

void ed_tools(ac_save_t *s)
{
    static const char *const m[] = { "Verify checksums", "Slot analyzer", "Convert (e+ <-> Animal Crossing)", "About this save" };
    int cur = 0;
    for (;;) {
        int r = ui_menu("Tools", m, 4, cur);
        if (r < 0) return;
        cur = r;
        if (r == 0) {
            char b[600];
            int n = ac_check_all_crc(s, b, sizeof b);
            ui_message("Checksums", n ? b : "All checksums are valid.");
        } else if (r == 1) show_analysis(s);
        else if (r == 2) convert(s);
        else {
            char b[400];
            static const char *const ct[] = { "raw", ".gci", ".gcs", "raw (Nintendont)" };
            snprintf(b, sizeof b, "%s\nContainer: %s\nSize: 0x%X\nSave starts at: 0x%X\nFile: %s", s->prof.display_name, ct[s->container], (unsigned)s->len, s->save_start,
                     s->path[0] ? s->path : "(not saved anywhere yet)");
            ui_message("About this save", b);
        }
    }
}

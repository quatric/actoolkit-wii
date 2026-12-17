/* e+ <-> GAFE conversion: a port of eplus_converter.py from ACToolkit (Linux). */
#include <stdlib.h>
#include <string.h>

#include "convert.h"

static int imin(int a, int b)
{
    return a < b ? a : b;
}

static void copy_bytes(const ac_save_t *src, size_t so, ac_save_t *dst, size_t d, size_t n)
{
    if (so + n <= src->len && d + n <= dst->len) memcpy(dst->data + d, src->data + so, n);
}

static void copy_patterns(const ac_save_t *src, ac_save_t *dst, size_t s_po, size_t d_po)
{
    const ac_profile_t *sp = &src->prof, *dp = &dst->prof;
    if (!sp->pattern_base || !dp->pattern_base) return;
    for (int slot = 0; slot < imin(sp->pattern_count, dp->pattern_count); slot++) {
        size_t sa = s_po + sp->pattern_base + slot * sp->pattern_stride,
               da = d_po + dp->pattern_base + slot * dp->pattern_stride;
        char t[64];
        if (sp->pat_title_size && dp->pat_title_size) {
            ac_read_gc_string(src, sa + sp->pat_title, imin(sp->pat_title_size, dp->pat_title_size), t, sizeof t);
            ac_write_gc_string(dst, da + dp->pat_title, t, dp->pat_title_size);
        }
        if (sp->pat_palette && dp->pat_palette) ac_w8(dst, da + dp->pat_palette, ac_u8(src, sa + sp->pat_palette));
        if (sp->pat_pixels_size && dp->pat_pixels_size)
            copy_bytes(src, sa + sp->pat_pixels, dst, da + dp->pat_pixels,
                       imin(sp->pat_pixels_size, dp->pat_pixels_size));
    }
}

static void copy_houses(const ac_save_t *src, ac_save_t *dst, size_t sb, size_t db)
{
    const ac_profile_t *sp = &src->prof, *dp = &dst->prof;
    if (!sp->house_start || !dp->house_start || !sp->room_stride || !dp->room_stride) return;
    for (int h = 0; h < imin(sp->house_count, dp->house_count); h++) {
        size_t sh = sb + sp->house_start + h * sp->house_stride, dh = db + dp->house_start + h * dp->house_stride;
        /* the headers differ (owner name 6 vs 8 bytes, ids moved), so only the rooms are copied */
        for (int r = 0; r < imin(sp->room_count, dp->room_count); r++)
            copy_bytes(src, sh + sp->room_start + r * sp->room_stride, dst, dh + dp->room_start + r * dp->room_stride,
                       imin(sp->room_stride, dp->room_stride));
    }
}

static void copy_stalk(const ac_save_t *src, ac_save_t *dst, size_t sb, size_t db)
{
    const ac_profile_t *sp = &src->prof, *dp = &dst->prof;
    if (!sp->stalk_base || !dp->stalk_base) return;
    ac_w16(dst, db + dp->stalk_base + dp->stalk_buy_offset, ac_u16(src, sb + sp->stalk_base + sp->stalk_buy_offset));
    for (int i = 0; i < imin(sp->stalk_sell_count, dp->stalk_sell_count); i++)
        ac_w16(dst, db + dp->stalk_base + dp->stalk_sell_offset + i * 2,
               ac_u16(src, sb + sp->stalk_base + sp->stalk_sell_offset + i * 2));
    if (sp->stalk_pattern_offset && dp->stalk_pattern_offset)
        ac_w16(dst, db + dp->stalk_base + dp->stalk_pattern_offset,
               imin(ac_u16(src, sb + sp->stalk_base + sp->stalk_pattern_offset), dp->stalk_pattern_max));
}

static void copy_core(const ac_save_t *src, ac_save_t *dst)
{
    const ac_profile_t *sp = &src->prof, *dp = &dst->prof;
    size_t sb = src->save_start, db = dst->save_start;
    char t[64];
    if (sp->town_name_offset && dp->town_name_offset) {
        ac_get_town_name(src, 0, t, sizeof t);
        ac_write_gc_string(dst, db + dp->town_name_offset, t, dp->p_name_max);
    }
    if (sp->town_id_offset && dp->town_id_offset)
        ac_w16(dst, db + dp->town_id_offset, ac_u16(src, sb + sp->town_id_offset));

    for (int p = 0; p < imin(sp->player_count, dp->player_count); p++) {
        size_t spo = sb + sp->player_start + p * sp->player_stride, dpo = db + dp->player_start + p * dp->player_stride;
        ac_read_gc_string(src, spo + sp->p_name, sp->p_name_max, t, sizeof t);
        ac_write_gc_string(dst, dpo + dp->p_name, t, dp->p_name_max);
        ac_read_gc_string(src, spo + sp->p_town_name, sp->p_name_max, t, sizeof t);
        ac_write_gc_string(dst, dpo + dp->p_town_name, t, dp->p_name_max);
        uint32_t wallet = ac_u32(src, spo + sp->p_wallet);
        ac_w32(dst, dpo + dp->p_wallet, wallet < 99999u ? wallet : 99999u);
        uint32_t bank = ac_u32(src, spo + sp->p_bank);
        ac_w32(dst, dpo + dp->p_bank, bank < 999999999u ? bank : 999999999u);
        if (sp->p_debt && dp->p_debt) ac_w32(dst, dpo + dp->p_debt, ac_u32(src, spo + sp->p_debt));
        for (int i = 0; i < imin(sp->p_pockets_count, dp->p_pockets_count); i++)
            ac_w16(dst, dpo + dp->p_pockets + i * 2, ac_u16(src, spo + sp->p_pockets + i * 2));
        ac_w8(dst, dpo + dp->p_face, ac_u8(src, spo + sp->p_face));
        if (sp->p_shirt && dp->p_shirt) ac_w16(dst, dpo + dp->p_shirt, ac_u16(src, spo + sp->p_shirt));
        if (sp->p_held_item && dp->p_held_item) ac_w16(dst, dpo + dp->p_held_item, ac_u16(src, spo + sp->p_held_item));
        if (sp->p_tan && dp->p_tan) ac_w8(dst, dpo + dp->p_tan, ac_u8(src, spo + sp->p_tan));
        copy_patterns(src, dst, spo, dpo);
    }

    for (int i = 0; i < imin(sp->town_item_count, dp->town_item_count); i++)
        ac_w16(dst, db + dp->town_data_offset + i * 2, ac_town_item(src, i));
    for (int i = 0; i < imin(sp->acre_count, dp->acre_count); i++)
        ac_w16(dst, db + dp->acre_data_offset + i * 2, ac_acre(src, i));
    if (sp->buried_data_offset && dp->buried_data_offset)
        copy_bytes(src, sb + sp->buried_data_offset, dst, db + dp->buried_data_offset,
                   imin(sp->buried_data_size, dp->buried_data_size));

    for (int v = 0; v < imin(imin(sp->villager_count, dp->villager_count), 15);
         v++) { /* the town's 15; islanders live elsewhere */
        size_t svo = sb + sp->villager_start + v * sp->villager_stride,
               dvo = db + dp->villager_start + v * dp->villager_stride;
        int vid = ac_u16(src, svo + sp->v_id);
        ac_w16(dst, dvo + dp->v_id, vid);
        if (vid == 0) continue;
        ac_w8(dst, dvo + dp->v_personality, ac_u8(src, svo + sp->v_personality));
        ac_read_gc_string(src, svo + sp->v_catchphrase, sp->v_catchphrase_max, t, sizeof t);
        ac_write_gc_string(dst, dvo + dp->v_catchphrase, t, dp->v_catchphrase_max);
        ac_w16(dst, dvo + dp->v_shirt, ac_u16(src, svo + sp->v_shirt));
    }

    copy_houses(src, dst, sb, db);
    copy_stalk(src, dst, sb, db);
    if (sp->nook_style_offset && dp->nook_style_offset)
        ac_w8(dst, db + dp->nook_style_offset, ac_u8(src, sb + sp->nook_style_offset));
    if (sp->grass_type_offset && dp->grass_type_offset)
        ac_w8(dst, db + dp->grass_type_offset, ac_u8(src, sb + sp->grass_type_offset));
}

static bool make_dst(ac_save_t *dst, game_type_t gt, const char *id, int start)
{
    uint8_t *b = calloc(1, 0x72040);
    if (!b) return false;
    memcpy(b, id, 4);
    ac_init(dst);
    dst->data = b;
    dst->len = 0x72040;
    dst->game_type = gt;
    dst->container = CT_GCI;
    dst->save_start = start;
    ac_profile_for(gt, &dst->prof);
    dst->prof.save_data_start = start;
    return true;
}

bool ac_convert_eplus_to_gafe(const ac_save_t *src, ac_save_t *dst)
{
    if (!ac_is_eplus(src) || !make_dst(dst, GT_GC_VANILLA, "GAFE", 0x26040)) return false;
    copy_core(src, dst);
    dst->modified = true;
    return true;
}

bool ac_convert_gafe_to_eplus(const ac_save_t *src, ac_save_t *dst)
{
    if ((src->game_type != GT_GC_VANILLA && src->game_type != GT_GC_DELUXE) ||
        !make_dst(dst, GT_GC_EPLUS, "GAEJ", 0x10040))
        return false;
    copy_core(src, dst);
    dst->modified = true;
    return true;
}

/* The save handler: a port of save_handler.py from ACToolkit (Linux). See save.h. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "data.h"
#include "save.h"

#define PLAYER_COUNT        4
#define EMPTY_PLAYER_CRC    0xE4A45761u
#define CRC_SEED_DEFAULT    0xFFFFFFFFu
#define CRC_SEED_BUILDINGS  0x12141018u
#define CRC_SEED_DLC        0x04201018u
#define DLC_CRC_OFFSET      0x20F320
#define DLC_ITEMS_OFFSET    0x20F324
#define DLC_END_OFFSET      (DLC_ITEMS_OFFSET + DLC_SLOT_COUNT * DLC_SLOT_SIZE)
#define DLC_ASH0_SIZE       0x1E70
#define DLC_VALID_MARKER    0x1701
#define CATALOG_BITMAP_OFF  0x72DA
#define CATALOG_BITMAP_SIZE 512
#define MUSEUM_BASE         0x7352A

const catalog_range_t ac_catalog_ranges[] = {
    {"furniture", 0xB710, 0xC248}, {"paper", 0x9640, 0x974C},     {"wallpaper", 0x9FA0, 0xA100},
    {"flooring", 0xA2C0, 0xA418},  {"clothes", 0xA518, 0xAA80},   {"umbrella", 0xAA90, 0xAB18},
    {"headgear1", 0xAC20, 0xAD5C}, {"headgear2", 0xADB0, 0xAE7C}, {"glasses", 0xAF40, 0xAFFC},
    {"gyroids", 0xB3F0, 0xB5EC},   {"fossils", 0xCC28, 0xCD10},   {"music", 0xD000, 0xD138},
};
const int ac_catalog_range_count = sizeof(ac_catalog_ranges) / sizeof(ac_catalog_ranges[0]);

/* GC catalog sub-regions, player relative: offset, bytes */
static const struct {
    const char *name;
    int off, size;
} GC_CAT[] = {
    {"furniture", 0x1108, 172}, {"wallpaper", 0x11B4, 12}, {"carpet", 0x11C0, 12},
    {"paper", 0x11CC, 8},       {"music", 0x11D4, 8},
};
/* Encyclopedia bits overlap the furniture bitfield: bits set in the mask are catalog, clear are encyclopedia. */
static const struct {
    int off;
    uint8_t mask;
} GC_ENC[] = {
    {0x1164, 0x00}, {0x1165, 0x03}, {0x1166, 0xFF}, {0x1167, 0xFF}, {0x1168, 0x00}, {0x1169, 0x00},
    {0x116A, 0x00}, {0x116B, 0x00}, {0x116C, 0x00}, {0x116D, 0x00}, {0x116E, 0x00}, {0x116F, 0x00},
    {0x1170, 0xFF}, {0x1171, 0xFF}, {0x1172, 0xFF}, {0x1173, 0xFC},
};

const char *const ac_building_names[AC_BUILDING_COUNT] = {
    "Player House A",
    "Player House B",
    "Player House C",
    "Player House D",
    "(4)",
    "(5)",
    "(6)",
    "(7)",
    "Neighbor House 1",
    "Neighbor House 2",
    "Neighbor House 3",
    "Neighbor House 4",
    "Neighbor House 5",
    "Neighbor House 6",
    "Neighbor House 7",
    "Neighbor House 8",
    "Neighbor House 9",
    "Neighbor House 10",
    "Town Hall",
    "Gate",
    "Nook's Store",
    "Able Sister's Store",
    "Museum",
    "Bulletin Board",
    "New Year's Sign",
    "Chip's Stand",
    "Nat's Stand",
    "Lighthouse",
    "Windmill",
    "Fountain",
    "Harvest Festival Table 1",
    "Harvest Festival Table 2",
    "Gulliver's UFO",
    "Pave's Sign",
    "Bus Stop",
};

const char *const ac_dlc_langs[10] = {"ja", "en_us", "es_us", "fra_us", "en_eu", "de", "it", "es_eu", "fra_eu", "kr"};

/* ====================================================================== lifecycle */

void ac_init(ac_save_t *s)
{
    memset(s, 0, sizeof(*s));
}

void ac_free(ac_save_t *s)
{
    free(s->data);
    ac_init(s);
}

static void detect_deluxe(ac_save_t *s);

bool ac_load(ac_save_t *s, uint8_t *buf, size_t len, const char *path)
{
    game_type_t gt;
    container_t ct;
    int start;
    if (len > 8u * 1024 * 1024 || !ac_detect(buf, len, &gt, &ct, &start)) return false;
    free(s->data);
    s->data = buf;
    s->len = len;
    snprintf(s->path, sizeof(s->path), "%s", path ? path : "");
    s->modified = false;
    s->game_type = gt;
    s->container = ct;
    s->save_start = start;
    ac_profile_for(gt, &s->prof);
    s->prof.save_data_start = start;
    if (ac_is_gc(s) && !ac_is_eplus(s)) detect_deluxe(s);
    return true;
}

bool ac_open(ac_save_t *s, const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > 8 * 1024 * 1024) {
        fclose(f);
        return false;
    }
    uint8_t *b = malloc(n);
    if (!b || fread(b, 1, n, f) != (size_t)n) {
        free(b);
        fclose(f);
        return false;
    }
    fclose(f);
    if (!ac_load(s, b, n, path)) {
        free(b);
        return false;
    }
    return true;
}

static void detect_deluxe(ac_save_t *s)
{
    size_t off = ac_soff(s, 0x241A8);
    bool deluxe = false;
    if (off < s->len && (s->data[off] & 0xF0))
        deluxe = true;
    else {
        off = ac_soff(s, 0x2048E);
        if (off + 1 < s->len) {
            int trend = ac_u16(s, off);
            if (trend >= 3 && trend <= 6) deluxe = true;
        }
    }
    if (!deluxe) return;
    s->game_type = GT_GC_DELUXE;
    s->prof.game_type = GT_GC_DELUXE;
    s->prof.display_name = "Animal Crossing Deluxe (GameCube)";
    s->prof.stalk_pattern_max = 4;
    s->prof.p_bank = 0x1238;
}

void ac_prepare(ac_save_t *s)
{
    ac_update_all_crc(s);
    if (ac_is_gc(s) && s->prof.is_duplicated) {
        size_t st = s->save_start, sz = s->prof.save_payload_size;
        if (st + 2 * sz <= s->len) memcpy(s->data + st + sz, s->data + st, sz);
    }
}

bool ac_save(ac_save_t *s, const char *path)
{
    if (!s->data) return false;
    ac_prepare(s);
    const char *target = path ? path : s->path;
    if (!target[0]) return false;
    FILE *f = fopen(target, "wb");
    if (!f) return false;
    bool ok = fwrite(s->data, 1, s->len, f) == s->len;
    ok = fclose(f) == 0 && ok;
    if (ok) {
        snprintf(s->path, sizeof(s->path), "%s", target);
        s->modified = false;
    }
    return ok;
}

/* ====================================================================== bytes */

bool ac_in_range(const ac_save_t *s, size_t off, size_t n)
{
    return s->data && off + n <= s->len && off + n >= off;
}

uint8_t ac_u8(const ac_save_t *s, size_t off)
{
    return ac_in_range(s, off, 1) ? s->data[off] : 0;
}
uint16_t ac_u16(const ac_save_t *s, size_t off)
{
    return ac_in_range(s, off, 2) ? (uint16_t)(s->data[off] << 8 | s->data[off + 1]) : 0;
}
uint32_t ac_u32(const ac_save_t *s, size_t off)
{
    return ac_in_range(s, off, 4)
               ? (uint32_t)s->data[off] << 24 | s->data[off + 1] << 16 | s->data[off + 2] << 8 | s->data[off + 3]
               : 0;
}
void ac_w8(ac_save_t *s, size_t off, uint32_t v)
{
    if (!ac_in_range(s, off, 1)) return;
    s->data[off] = v;
    s->modified = true;
}
void ac_w16(ac_save_t *s, size_t off, uint32_t v)
{
    if (!ac_in_range(s, off, 2)) return;
    s->data[off] = v >> 8, s->data[off + 1] = v;
    s->modified = true;
}
void ac_w32(ac_save_t *s, size_t off, uint32_t v)
{
    if (!ac_in_range(s, off, 4)) return;
    s->data[off] = v >> 24, s->data[off + 1] = v >> 16, s->data[off + 2] = v >> 8, s->data[off + 3] = v;
    s->modified = true;
}

/* ====================================================================== strings */

static int utf8_get(const char **p)
{
    const uint8_t *s = (const uint8_t *)*p;
    int c = s[0];
    if (!c) return 0;
    int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
    int cp = n == 1 ? c : c & (0xFF >> (n + 1));
    for (int i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) {
            *p += i;
            return 0xFFFD;
        }
        cp = cp << 6 | (s[i] & 0x3F);
    }
    *p += n;
    return cp;
}

static int utf8_put(uint32_t cp, char *o)
{
    if (cp < 0x80) {
        o[0] = cp;
        return 1;
    }
    if (cp < 0x800) {
        o[0] = 0xC0 | cp >> 6;
        o[1] = 0x80 | (cp & 63);
        return 2;
    }
    if (cp < 0x10000) {
        o[0] = 0xE0 | cp >> 12;
        o[1] = 0x80 | ((cp >> 6) & 63);
        o[2] = 0x80 | (cp & 63);
        return 3;
    }
    o[0] = 0xF0 | cp >> 18;
    o[1] = 0x80 | ((cp >> 12) & 63);
    o[2] = 0x80 | ((cp >> 6) & 63);
    o[3] = 0x80 | (cp & 63);
    return 4;
}

static bool cp_space(int cp)
{
    return cp == ' ' || cp == 0xA0 || cp == 0x3000 || (cp >= 0x2000 && cp <= 0x200A) || (cp >= 9 && cp <= 13);
}

/* The single codepoint a table entry stands for, or -1 for the multi-letter ones. */
static int table_cp(const char *e)
{
    const char *p = e;
    int cp = utf8_get(&p);
    return *p ? -1 : cp;
}

static const char *const *char_table(const ac_save_t *s)
{
    return ac_is_eplus(s) ? eplus_chars : gc_chars;
}

static int gc_reverse(const ac_save_t *s, int cp)
{
    const char *const *t = char_table(s);
    for (int i = 0; i < 256; i++) {
        const char *e = t[i];
        if (!strcmp(e, "\xEF\xBF\xBD") || !strcmp(e, "\x7f") || !strcmp(e, "\n")) continue;
        if (table_cp(e) == cp) return i;
    }
    return -1;
}

bool ac_can_encode(const ac_save_t *s, uint32_t cp)
{
    if (!ac_is_gc(s)) return cp > 0 && cp < 0x10000;
    return gc_reverse(s, cp) >= 0;
}

static void trim_end(char *out)
{
    /* rstrip(): drop trailing whitespace codepoints */
    size_t n = strlen(out);
    while (n) {
        if (out[n - 1] == ' ') {
            out[--n] = 0;
            continue;
        }
        /* NBSP (C2 A0) and ideographic space (E3 80 80) */
        if (n >= 2 && (uint8_t)out[n - 2] == 0xC2 && (uint8_t)out[n - 1] == 0xA0) {
            n -= 2;
            out[n] = 0;
            continue;
        }
        if (n >= 3 && (uint8_t)out[n - 3] == 0xE3 && (uint8_t)out[n - 2] == 0x80 && (uint8_t)out[n - 1] == 0x80) {
            n -= 3;
            out[n] = 0;
            continue;
        }
        break;
    }
}

void ac_read_gc_string(const ac_save_t *s, size_t off, int max, char *out, size_t outsz)
{
    out[0] = 0;
    if (!ac_in_range(s, off, max)) return;
    const char *const *t = char_table(s);
    size_t o = 0;
    for (int i = 0; i < max; i++) {
        int b = s->data[off + i];
        if (b == 0x7F) break;
        const char *e = t[b];
        if (!strcmp(e, "\xEF\xBF\xBD")) break;
        if (!strcmp(e, "\n")) e = " ";
        size_t l = strlen(e);
        if (o + l + 1 > outsz) break;
        memcpy(out + o, e, l);
        o += l;
    }
    out[o] = 0;
    trim_end(out);
}

void ac_write_gc_string(ac_save_t *s, size_t off, const char *text, int max)
{
    if (!ac_in_range(s, off, max)) return;
    const char *p = text;
    for (int i = 0; i < max; i++) {
        int b = 0x20;
        if (*p) {
            int cp = utf8_get(&p);
            int r = gc_reverse(s, cp);
            if (r >= 0) b = r;
        }
        s->data[off + i] = b;
    }
    s->modified = true;
}

void ac_read_utf16(const ac_save_t *s, size_t off, int bytes, char *out, size_t outsz)
{
    out[0] = 0;
    if (!ac_in_range(s, off, bytes)) return;
    size_t o = 0;
    for (int i = 0; i + 1 < bytes; i += 2) {
        int c = s->data[off + i] << 8 | s->data[off + i + 1];
        if (!c) break;
        if (c >= 0xD800 && c < 0xE000) c = '?';
        char tmp[4];
        int l = utf8_put(c, tmp);
        if (o + l + 1 > outsz) break;
        memcpy(out + o, tmp, l);
        o += l;
    }
    out[o] = 0;
}

void ac_write_utf16(ac_save_t *s, size_t off, const char *text, int max_chars, int bytes)
{
    if (!ac_in_range(s, off, bytes)) return;
    memset(s->data + off, 0, bytes);
    const char *p = text;
    for (int i = 0; i < max_chars && i * 2 + 1 < bytes && *p; i++) {
        int cp = utf8_get(&p);
        if (cp >= 0x10000 || (cp >= 0xD800 && cp < 0xE000)) cp = '?';
        s->data[off + i * 2] = cp >> 8;
        s->data[off + i * 2 + 1] = cp;
    }
    s->modified = true;
}

void ac_read_string(const ac_save_t *s, size_t off, int max, char *out, size_t outsz)
{
    if (ac_is_gc(s))
        ac_read_gc_string(s, off, max, out, outsz);
    else
        ac_read_utf16(s, off, max * 2, out, outsz);
}

void ac_write_string(ac_save_t *s, size_t off, const char *text, int max)
{
    if (ac_is_gc(s))
        ac_write_gc_string(s, off, text, max);
    else
        ac_write_utf16(s, off, text, max, max * 2);
}

/* ====================================================================== checksums */

static uint32_t crc_table[256];

static void crc_init(void)
{
    if (crc_table[1]) return;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++)
            c = (c & 1) ? (c >> 1) ^ 0xEDB88320u : c >> 1;
        crc_table[i] = c;
    }
}

/* The game's CRC32 (reflected, 0xEDB88320) over a raw buffer, with the save's seed convention. */
static uint32_t crc_buf(const uint8_t *d, size_t len, uint32_t seed)
{
    crc_init();
    uint32_t r = seed;
    for (size_t i = 0; i < len; i++)
        r = ((r >> 8) & 0x00FFFFFF) ^ crc_table[(r ^ d[i]) & 0xFF];
    return ~r;
}

static uint32_t crc_stream(const ac_save_t *s, size_t start, size_t end, uint32_t seed)
{
    if (end > s->len) end = s->len;
    if (start >= end) return crc_buf(NULL, 0, seed);
    return crc_buf(s->data + start, end - start, seed);
}

/* A full-size BITM (one DLC slot, 0x2000 bytes) ends in a CRC32 over the rest, seeded CRC_SEED_DLC, stored
 * big-endian. True when there is no embedded CRC to check (a shorter file) or it matches. */
bool ac_bitm_crc_ok(const uint8_t *raw, size_t n)
{
    if (n < 0x18C || memcmp(raw, "BITM", 4)) return false; /* not a BITM at all */
    if (n < DLC_SLOT_SIZE) return true;                    /* no trailing CRC in a partial file */
    uint32_t want = (uint32_t)raw[DLC_SLOT_SIZE - 4] << 24 | raw[DLC_SLOT_SIZE - 3] << 16 |
                    raw[DLC_SLOT_SIZE - 2] << 8 | raw[DLC_SLOT_SIZE - 1];
    return crc_buf(raw, DLC_SLOT_SIZE - 4, CRC_SEED_DLC) == want;
}

static uint32_t crc_region(ac_save_t *s, size_t crc_off, size_t start, size_t end, uint32_t seed, bool write)
{
    uint32_t c = crc_stream(s, start, end, seed);
    if (write) ac_w32(s, crc_off, c);
    return c;
}

uint32_t ac_crc_a(ac_save_t *s, int p, bool write)
{
    size_t po = ac_player_offset(s, p);
    return crc_region(s, 0x1140 + po, 0x1144 + po, 0x86E0 + po, CRC_SEED_DEFAULT, write);
}
uint32_t ac_crc_b(ac_save_t *s, bool w)
{
    return crc_region(s, 0x5EC60, 0x5EC64, 0x735E0, CRC_SEED_DEFAULT, w);
}
uint32_t ac_crc_c(ac_save_t *s, bool w)
{
    return crc_region(s, 0x5EB04, 0x5EB08, 0x5EC5A, CRC_SEED_BUILDINGS, w);
}
uint32_t ac_crc_d(ac_save_t *s, bool w)
{
    return crc_region(s, 0x73600, 0x73604, 0x20F320, CRC_SEED_DEFAULT, w);
}
uint32_t ac_crc_dlc(ac_save_t *s, bool w)
{
    return crc_region(s, DLC_CRC_OFFSET, DLC_ITEMS_OFFSET, DLC_END_OFFSET, CRC_SEED_DLC, w);
}

static uint16_t gc_checksum(const ac_save_t *s)
{
    size_t start = s->save_start, end = start + s->prof.save_payload_size;
    if (end > s->len) end = s->len & ~(size_t)1;
    size_t ck = start + 0x12;
    uint32_t total = 0;
    for (size_t off = start; off + 1 < end + 1 && off < end; off += 2)
        if (off != ck) total = (total + (s->data[off] << 8 | s->data[off + 1])) & 0xFFFF;
    return (-total) & 0xFFFF;
}

void ac_update_all_crc(ac_save_t *s)
{
    if (ac_is_gc(s)) {
        ac_w16(s, s->save_start + 0x12, gc_checksum(s));
        return;
    }
    for (int p = 0; p < PLAYER_COUNT; p++)
        ac_crc_a(s, p, true);
    ac_crc_b(s, true);
    ac_crc_c(s, true);
    ac_crc_d(s, true);
    ac_crc_dlc(s, true);
}

int ac_check_all_crc(ac_save_t *s, char *out, size_t outsz)
{
    int bad = 0;
    size_t o = 0;
    out[0] = 0;
#define MISMATCH(...)                                                                                                  \
    do {                                                                                                               \
        bad++;                                                                                                         \
        if (o < outsz) o += snprintf(out + o, outsz - o, __VA_ARGS__);                                                 \
    } while (0)
    if (ac_is_gc(s)) {
        unsigned st = ac_u16(s, s->save_start + 0x12), c = gc_checksum(s);
        if (st != c) MISMATCH("GC checksum: stored=0x%04X computed=0x%04X\n", st, c);
        return bad;
    }
    for (int p = 0; p < PLAYER_COUNT; p++) {
        uint32_t st = ac_u32(s, 0x1140 + ac_player_offset(s, p)), c = ac_crc_a(s, p, false);
        if (st != c) MISMATCH("CRC-A player %d: stored=0x%08X computed=0x%08X\n", p, (unsigned)st, (unsigned)c);
    }
    uint32_t st = ac_u32(s, 0x5EC60), c = ac_crc_b(s, false);
    if (st != c) MISMATCH("CRC-B (town): stored=0x%08X computed=0x%08X\n", (unsigned)st, (unsigned)c);
    st = ac_u32(s, 0x5EB04), c = ac_crc_c(s, false);
    if (st != c) MISMATCH("CRC-C (buildings): stored=0x%08X computed=0x%08X\n", (unsigned)st, (unsigned)c);
    st = ac_u32(s, 0x73600), c = ac_crc_d(s, false);
    if (st != c) MISMATCH("CRC-D (extended): stored=0x%08X computed=0x%08X\n", (unsigned)st, (unsigned)c);
    st = ac_u32(s, DLC_CRC_OFFSET), c = ac_crc_dlc(s, false);
    if (st != c) MISMATCH("CRC-DLC: stored=0x%08X computed=0x%08X\n", (unsigned)st, (unsigned)c);
#undef MISMATCH
    return bad;
}

/* ====================================================================== player */

size_t ac_player_offset(const ac_save_t *s, int p)
{
    if (p < 0 || p >= PLAYER_COUNT) p = 0;
    return ac_soff(s, s->prof.player_start) + (size_t)s->prof.player_stride * p;
}

bool ac_player_exists(ac_save_t *s, int p)
{
    if (ac_is_gc(s)) {
        size_t off = ac_player_offset(s, p) + s->prof.p_name;
        int max = s->prof.p_name_max;
        if (!ac_in_range(s, off, max)) return false;
        bool all20 = true, any = false;
        for (int i = 0; i < max; i++) {
            if (s->data[off + i] != 0x20) all20 = false;
            if (s->data[off + i]) any = true;
        }
        return !all20 && any;
    }
    return ac_crc_a(s, p, false) != EMPTY_PLAYER_CRC;
}

static uint32_t umin(uint32_t a, uint32_t b)
{
    return a < b ? a : b;
}

uint32_t ac_get_wallet(const ac_save_t *s, int p)
{
    return ac_u32(s, ac_player_offset(s, p) + s->prof.p_wallet);
}
void ac_set_wallet(ac_save_t *s, int p, uint32_t v)
{
    ac_w32(s, ac_player_offset(s, p) + s->prof.p_wallet, umin(v, 99999));
}
uint32_t ac_get_bank(const ac_save_t *s, int p)
{
    return ac_u32(s, ac_player_offset(s, p) + s->prof.p_bank);
}
void ac_set_bank(ac_save_t *s, int p, uint32_t v)
{
    ac_w32(s, ac_player_offset(s, p) + s->prof.p_bank, umin(v, 999999999));
}
uint32_t ac_get_debt(const ac_save_t *s, int p)
{
    return s->prof.p_debt ? ac_u32(s, ac_player_offset(s, p) + s->prof.p_debt) : 0;
}
void ac_set_debt(ac_save_t *s, int p, uint32_t v)
{
    if (s->prof.p_debt) ac_w32(s, ac_player_offset(s, p) + s->prof.p_debt, v);
}
/* dPrivateData_c::mNookPoints, mNookPointsLifetime, mNookPointsMax (kind 0, 1, 2): the Bell Points at Nook's
 * point machine. (Not the Happy Room Academy score, which is ac_get_hra_score.) */
uint32_t ac_get_nook_points(const ac_save_t *s, int p, int kind)
{
    return ac_is_accf(s) && kind >= 0 && kind < 3 ? ac_u16(s, 0x7FC0 + 2 * kind + ac_player_offset(s, p)) : 0;
}
void ac_set_nook_points(ac_save_t *s, int p, int kind, uint32_t v)
{
    if (ac_is_accf(s) && kind >= 0 && kind < 3) ac_w16(s, 0x7FC0 + 2 * kind + ac_player_offset(s, p), umin(v, 65535));
}
uint32_t ac_get_points(const ac_save_t *s, int p)
{
    return ac_get_nook_points(s, p, 0);
}
void ac_set_points(ac_save_t *s, int p, uint32_t v)
{
    ac_set_nook_points(s, p, 0, v);
}
/* dPrivateHRAInfo_c::mLastScore, the points of the last Happy Room Academy rating */
uint32_t ac_get_hra_score(const ac_save_t *s, int p)
{
    return ac_is_accf(s) ? ac_u32(s, 0x114C + ac_player_offset(s, p)) : 0;
}
void ac_set_hra_score(ac_save_t *s, int p, uint32_t v)
{
    if (ac_is_accf(s)) ac_w32(s, 0x114C + ac_player_offset(s, p), v);
}
/* dPrivateData_c::mBirthday. The month is stored 0-based (0 = January, 11 = December); the day is 1-based.
 * (Villager birthdays, in contrast, are stored 1-based - see ac_get_villager_birthday.) */
bool ac_get_player_birthday(const ac_save_t *s, int p, int *month, int *day)
{
    if (!ac_is_accf(s)) return false;
    size_t o = ac_player_offset(s, p);
    *month = ac_u8(s, o + 0x8406) + 1;
    *day = ac_u8(s, o + 0x8407);
    return true;
}
void ac_set_player_birthday(ac_save_t *s, int p, int month, int day)
{
    if (!ac_is_accf(s) || month < 1 || month > 12 || day < 1 || day > 31) return;
    size_t o = ac_player_offset(s, p);
    ac_w8(s, o + 0x8406, month - 1);
    ac_w8(s, o + 0x8407, day);
}
void ac_get_player_name(const ac_save_t *s, int p, char *out, size_t n)
{
    ac_read_string(s, ac_player_offset(s, p) + s->prof.p_name, s->prof.p_name_max, out, n);
}

void ac_get_town_name(const ac_save_t *s, int p, char *out, size_t n)
{
    if (ac_is_gc(s) && s->prof.town_name_offset) {
        ac_read_string(s, ac_soff(s, s->prof.town_name_offset), s->prof.p_name_max, out, n);
        return;
    }
    ac_read_string(s, ac_player_offset(s, p) + s->prof.p_town_name, s->prof.p_name_max, out, n);
}

void ac_set_town_name(ac_save_t *s, const char *name, int p)
{
    if (!name || !*name) return;
    int max = s->prof.p_name_max;
    if (ac_is_gc(s) && s->prof.town_name_offset) {
        ac_write_string(s, ac_soff(s, s->prof.town_name_offset), name, max);
    }
    for (int i = 0; i < s->prof.player_count; i++)
        if (i == p || ac_player_exists(s, i))
            ac_write_string(s, ac_player_offset(s, i) + s->prof.p_town_name, name, max);
}

int ac_get_town_id(const ac_save_t *s, int p)
{
    if (ac_is_gc(s) && s->prof.town_id_offset) return ac_u16(s, ac_soff(s, s->prof.town_id_offset));
    return ac_u16(s, 0x7EE2 + ac_player_offset(s, p));
}

/* ====================================================================== islands (GameCube), as ACSE edits them
 * Animal Crossing: one island (Island_c at 0x22540): name, two acres of items at +0x14, the cabana room at +0x420, the
 * islander (an 0x988 villager) at +0xF00, buried bits at +0x1888; its two acre ids at 0x17420.
 * e+: one island a player at 0xC560 + player * 0x3860: name (6), items at +0x10, cabana +0x418, flag pattern +0xD00,
 * islander (0x680) +0xF20, buried +0x15A0, left / right acre choice (0-3) +0x15E0, bought flag (bit 7) +0x15FB. */
int ac_island_count(const ac_save_t *s)
{
    return !ac_is_gc(s) || !s->prof.has_island ? 0 : ac_is_eplus(s) ? 4 : 1;
}

static size_t island_base(const ac_save_t *s, int i)
{
    if (i < 0 || i >= ac_island_count(s)) i = 0;
    return ac_soff(s, ac_is_eplus(s) ? 0xC560 + i * 0x3860 : 0x22540);
}
static size_t island_field(const ac_save_t *s, int i, int ac, int ep)
{
    return island_base(s, i) + (ac_is_eplus(s) ? ep : ac);
}

void ac_get_island_name_at(const ac_save_t *s, int i, char *out, size_t n)
{
    out[0] = 0;
    if (ac_island_count(s)) ac_read_string(s, island_base(s, i), ac_is_eplus(s) ? 6 : 8, out, n);
}
void ac_set_island_name_at(ac_save_t *s, int i, const char *name)
{
    if (ac_island_count(s) && name && *name) ac_write_string(s, island_base(s, i), name, ac_is_eplus(s) ? 6 : 8);
}
void ac_get_island_name(const ac_save_t *s, char *out, size_t n)
{
    ac_get_island_name_at(s, 0, out, n);
}
void ac_set_island_name(ac_save_t *s, const char *name)
{
    ac_set_island_name_at(s, 0, name);
}

/* idx: acre * 256 + row * 16 + column, acre 0 the left one */
uint16_t ac_island_item(const ac_save_t *s, int i, int idx)
{
    return ac_island_count(s) && idx >= 0 && idx < 512 ? ac_u16(s, island_field(s, i, 0x14, 0x10) + idx * 2) : 0;
}
void ac_set_island_item(ac_save_t *s, int i, int idx, uint32_t v)
{
    if (ac_island_count(s) && idx >= 0 && idx < 512) ac_w16(s, island_field(s, i, 0x14, 0x10) + idx * 2, v);
}
/* a u16 of bits a row, as the town's: word acre * 16 + row, bit column */
bool ac_island_buried(const ac_save_t *s, int i, int x, int y)
{
    if (!ac_island_count(s) || x < 0 || x >= 32 || y < 0 || y >= 16) return false;
    return ac_u16(s, island_field(s, i, 0x1888, 0x15A0) + ((x / 16) * 16 + y) * 2) >> (x % 16) & 1;
}
void ac_toggle_island_buried(ac_save_t *s, int i, int x, int y)
{
    if (!ac_island_count(s) || x < 0 || x >= 32 || y < 0 || y >= 16) return;
    size_t o = island_field(s, i, 0x1888, 0x15A0) + ((x / 16) * 16 + y) * 2;
    ac_w16(s, o, ac_u16(s, o) ^ 1u << (x % 16));
}
/* AC: the acre id itself; e+: which of the 4 left / right island acres (0-3) */
int ac_get_island_acre(const ac_save_t *s, int i, int side)
{
    if (!ac_island_count(s) || side < 0 || side > 1) return -1;
    return ac_is_eplus(s) ? ac_u8(s, island_base(s, i) + 0x15E0 + side) : ac_u16(s, ac_soff(s, 0x17420 + side * 2));
}
void ac_set_island_acre(ac_save_t *s, int i, int side, int v)
{
    if (!ac_island_count(s) || side < 0 || side > 1) return;
    if (ac_is_eplus(s)) {
        if (v >= 0 && v <= 3) ac_w8(s, island_base(s, i) + 0x15E0 + side, v);
    } else
        ac_w16(s, ac_soff(s, 0x17420 + side * 2), v);
}
int ac_island_bought(const ac_save_t *s, int i)
{
    return ac_is_eplus(s) ? ac_u8(s, island_base(s, i) + 0x15FB) >> 7 : -1;
}
void ac_set_island_bought(ac_save_t *s, int i, bool v)
{
    if (ac_is_eplus(s))
        ac_w8(s, island_base(s, i) + 0x15FB, (ac_u8(s, island_base(s, i) + 0x15FB) & 0x7F) | (v ? 0x80 : 0));
}
/* the cabana is one house room */
int ac_get_island_cabana(const ac_save_t *s, int i, uint16_t *out)
{
    if (!ac_island_count(s)) return 0;
    size_t o = island_field(s, i, 0x420, 0x418);
    for (int k = 0; k < 256; k++)
        out[k] = ac_u16(s, o + k * 2);
    return 256;
}
void ac_set_island_cabana(ac_save_t *s, int i, const uint16_t *items, int n)
{
    if (!ac_island_count(s)) return;
    size_t o = island_field(s, i, 0x420, 0x418);
    for (int k = 0; k < 256 && k < n; k++)
        ac_w16(s, o + k * 2, items[k]);
}
/* GC villager slots past the 15 town ones are the islanders */
int ac_islander_slot(const ac_save_t *s, int i)
{
    return ac_island_count(s) ? 15 + i : -1;
}

int ac_get_special_byte(const ac_save_t *s, int p)
{
    return ac_is_gc(s) ? 0 : ac_u8(s, 0x7EF6 + ac_player_offset(s, p));
}
uint32_t ac_get_donation(const ac_save_t *s)
{
    return ac_is_gc(s) ? 0 : ac_u32(s, 0x5EC7C);
}
void ac_set_donation(ac_save_t *s, uint32_t v)
{
    if (!ac_is_gc(s)) ac_w32(s, 0x5EC7C, v);
}

/* where the last rename changed the name (first 16), for the confirmation message */
static size_t rename_at[128];
static int rename_extra_from;
static int rename_n;
int ac_rename_count(void)
{
    return rename_n;
}
size_t ac_rename_offset(int i)
{
    return i >= 0 && i < rename_n && i < 128 ? rename_at[i] : 0;
}
int ac_rename_extra_from(void)
{
    return rename_extra_from;
}

/* town_id + town_name (+ special byte (+ player name)) is found all over an ACCF save: replace every copy */
static int replace_name_everywhere(ac_save_t *s, const uint8_t *pat, int plen, int name_off, const char *new_name,
                                   size_t limit)
{
    uint8_t nn[16];
    memset(nn, 0, sizeof(nn));
    const char *p = new_name;
    for (int i = 0; i < 8 && *p; i++) {
        int cp = utf8_get(&p);
        if (cp >= 0x10000) cp = '?';
        nn[i * 2] = cp >> 8, nn[i * 2 + 1] = cp;
    }
    int count = 0;
    size_t end = limit < s->len ? limit : s->len;
    for (size_t pos = 0x1140; pos + plen <= end;) {
        if (s->data[pos] == pat[0] && !memcmp(s->data + pos, pat, plen)) {
            memcpy(s->data + pos + name_off, nn, 16);
            s->modified = true;
            if (rename_n < 128) rename_at[rename_n] = pos + name_off;
            rename_n++;
            count++;
            pos += plen;
        } else
            pos++;
    }
    return count;
}

/* Patterns are built from the raw bytes in the save, so the match is exact whatever the name holds. The town
 * name is replaced wherever town_id + name appear, for every player (their special bytes differ). */
int ac_update_town_name(ac_save_t *s, int p, const char *new_name)
{
    if (ac_is_gc(s)) return 0;
    size_t po = ac_player_offset(s, p);
    uint8_t id[2], old[16], pat[18];
    memcpy(id, s->data + po + 0x7EE2, 2);
    memcpy(old, s->data + po + s->prof.p_town_name, 16); /* before anything is replaced */
    rename_n = 0;
    memcpy(pat, id, 2);
    memcpy(pat + 2, old, 16);
    int n = replace_name_everywhere(s, pat, 18, 2, new_name, 0x20F320); /* town id, then the name */
    memcpy(pat, old, 16);
    memcpy(pat + 16, id, 2);
    n += replace_name_everywhere(s, pat, 18, 0, new_name, 0x20F320); /* the name, then the town id: used too */
    rename_extra_from = rename_n;
    static const uint8_t zero[16];
    if (memcmp(old, zero, 16))
        n += replace_name_everywhere(s, old, 16, 0, new_name, 0x20F320); /* the name alone, wherever it is */
    return n;
}

int ac_update_player_name(ac_save_t *s, int p, const char *new_name)
{
    if (ac_is_gc(s)) return 0;
    size_t po = ac_player_offset(s, p);
    uint8_t pat[35];
    rename_n = 0;
    memcpy(pat, s->data + po + 0x7EE2, 2);
    memcpy(pat + 2, s->data + po + s->prof.p_town_name, 16);
    pat[18] = ac_get_special_byte(s, p);
    memcpy(pat + 19, s->data + po + s->prof.p_name, 16);
    return replace_name_everywhere(s, pat, 35, 19, new_name, 0x20F320);
}

/* ---- appearance */

int ac_get_face(const ac_save_t *s, int p)
{
    size_t po = ac_player_offset(s, p);
    return ac_is_gc(s) ? ac_u8(s, po + s->prof.p_face) : ac_u8(s, po + 0x840A) & 0x0F;
}
void ac_set_face(ac_save_t *s, int p, int v)
{
    size_t po = ac_player_offset(s, p);
    if (ac_is_gc(s)) {
        ac_w8(s, po + s->prof.p_face, v & 0xFF);
        return;
    }
    ac_w8(s, po + 0x840A, (ac_u8(s, po + 0x840A) & 0xF0) | (v & 0x0F));
}
int ac_get_hair(const ac_save_t *s, int p)
{
    return ac_is_gc(s) ? 0 : ac_u8(s, ac_player_offset(s, p) + 0x840B);
}
void ac_set_hair(ac_save_t *s, int p, int v)
{
    if (!ac_is_gc(s)) ac_w8(s, ac_player_offset(s, p) + 0x840B, v < 0 ? 0 : (v > 0x19 ? 0x19 : v));
}
int ac_get_hair_color(const ac_save_t *s, int p)
{
    return ac_is_gc(s) ? 0 : ac_u8(s, ac_player_offset(s, p) + 0x840C);
}
void ac_set_hair_color(ac_save_t *s, int p, int v)
{
    if (!ac_is_gc(s)) ac_w8(s, ac_player_offset(s, p) + 0x840C, v < 0 ? 0 : (v > 7 ? 7 : v));
}
int ac_get_tan(const ac_save_t *s, int p)
{
    size_t po = ac_player_offset(s, p);
    return ac_is_gc(s) ? ac_u8(s, po + s->prof.p_tan) : ac_u8(s, po + 0x8418);
}
void ac_set_tan(ac_save_t *s, int p, int v)
{
    size_t po = ac_player_offset(s, p);
    ac_w8(s, ac_is_gc(s) ? po + s->prof.p_tan : po + 0x8418, ac_is_gc(s) ? v & 0xFF : (v > 15 ? 15 : v < 0 ? 0 : v));
}
/* dPrivateData_c::mShoeColor and mShoeKind (0: no shoes) */
int ac_get_shoe_color(const ac_save_t *s, int p)
{
    return ac_is_gc(s) ? 0 : ac_u8(s, ac_player_offset(s, p) + 0x8416);
}
void ac_set_shoe_color(ac_save_t *s, int p, int v)
{
    if (!ac_is_gc(s)) ac_w8(s, ac_player_offset(s, p) + 0x8416, v & 0xFF);
}

void ac_get_emotions(const ac_save_t *s, int p, int out[4])
{
    for (int i = 0; i < 4; i++) {
        int b = ac_is_gc(s) ? 0xFF : ac_u8(s, 0x8634 + ac_player_offset(s, p) + i);
        out[i] = b == 0xFF ? 0 : b + 1;
    }
}
void ac_set_emotions(ac_save_t *s, int p, const int e[4])
{
    if (ac_is_gc(s)) return;
    for (int i = 0; i < 4; i++)
        ac_w8(s, 0x8634 + ac_player_offset(s, p) + i, e[i] == 0 ? 0xFF : (e[i] - 1) & 0xFF);
}

/* ====================================================================== town */

int ac_get_nook_style(const ac_save_t *s)
{
    if (ac_is_gc(s)) return s->prof.nook_style_offset ? (ac_u8(s, ac_soff(s, s->prof.nook_style_offset)) >> 6) & 3 : 0;
    return ac_u8(s, 0x630C3);
}
void ac_set_nook_style(ac_save_t *s, int v)
{
    if (ac_is_gc(s)) {
        if (!s->prof.nook_style_offset) return;
        size_t off = ac_soff(s, s->prof.nook_style_offset);
        ac_w8(s, off, (ac_u8(s, off) & 0x3F) | ((v & 3) << 6));
        return;
    }
    ac_w8(s, 0x630C3, v & 0xFF);
    ac_w8(s, 0x630C3 + 4, v & 0xFF);
}
static size_t gc_town_misc(const ac_save_t *s)
{
    return ac_soff(s, ac_is_eplus(s) ? 0x22B18 : 0x20F18);
} /* station, weather */

int ac_get_native_fruit(const ac_save_t *s)
{
    int v = ac_is_accf(s) ? (ac_u16(s, 0x683C2) >> 2) & 0xFF
                          : ac_u16(s, ac_soff(s, ac_is_eplus(s) ? 0x2259C : 0x20688)) & 0xFF;
    return v > 4 ? 0 : v;
}
void ac_set_native_fruit(ac_save_t *s, int v)
{
    if (v < 0 || v > 4) return;
    if (ac_is_accf(s))
        ac_w16(s, 0x683C2, 0x9000 | v << 2);
    else
        ac_w16(s, ac_soff(s, ac_is_eplus(s) ? 0x2259C : 0x20688), 0x2800 | v);
}
int ac_get_weather(const ac_save_t *s)
{
    return ac_is_gc(s) ? ac_u8(s, gc_town_misc(s) + 1) >> 4 : -1;
}
void ac_set_weather(ac_save_t *s, int v)
{
    if (ac_is_gc(s) && v >= 0 && v <= 4) ac_w8(s, gc_town_misc(s) + 1, (ac_u8(s, gc_town_misc(s) + 1) & 0x0F) | v << 4);
}
int ac_get_train_station(const ac_save_t *s)
{
    return ac_is_gc(s) ? ac_u8(s, gc_town_misc(s)) : -1;
}
void ac_set_train_station(ac_save_t *s, int v)
{
    if (ac_is_gc(s) && v >= 0 && v <= 14) ac_w8(s, gc_town_misc(s), v);
}

int ac_get_grass_style(const ac_save_t *s)
{
    if (ac_is_gc(s)) {
        size_t off = ac_soff(s, s->prof.grass_type_offset);
        return off < s->len ? ac_u8(s, off) : 0;
    }
    return ac_u8(s, 0x6D5B7);
}
void ac_set_grass_style(ac_save_t *s, int v)
{
    if (v > 2) v = 2;
    if (ac_is_gc(s)) {
        size_t off = ac_soff(s, s->prof.grass_type_offset);
        if (off < s->len) ac_w8(s, off, v);
        return;
    }
    ac_w8(s, 0x6D5B7, v);
}
/* dSaveTownInfo_c::mPerfectDays (-1: the town isn't perfect), dSaveTown_c::mPublicWorksDays (255: no vote) and
 * dSaveBuilding_c::mHouseVariant (0-4, how the villagers' houses look) */
static size_t player_flag_base(int bank)
{
    static const size_t b[4] = {0x866B, 0x867F, 0x868F, 0x869F};
    return b[bank & 3];
}
int ac_player_flag_count(int bank)
{
    return bank == 0 ? 160 : 128;
}
bool ac_get_town_flag(const ac_save_t *s, int n)
{
    return !ac_is_gc(s) && n >= 0 && n < AC_TOWN_FLAGS && (ac_u8(s, 0x735C3 + n / 8) >> (n % 8) & 1);
}
void ac_set_town_flag(ac_save_t *s, int n, bool on)
{
    if (ac_is_gc(s) || n < 0 || n >= AC_TOWN_FLAGS) return;
    uint8_t b = ac_u8(s, 0x735C3 + n / 8);
    ac_w8(s, 0x735C3 + n / 8, on ? b | 1 << (n % 8) : b & ~(1 << (n % 8)));
}
bool ac_get_player_flag(const ac_save_t *s, int p, int bank, int n)
{
    return !ac_is_gc(s) && bank >= 0 && bank < 4 && n >= 0 && n < ac_player_flag_count(bank) &&
           (ac_u8(s, ac_player_offset(s, p) + player_flag_base(bank) + n / 8) >> (n % 8) & 1);
}
void ac_set_player_flag(ac_save_t *s, int p, int bank, int n, bool on)
{
    if (ac_is_gc(s) || bank < 0 || bank >= 4 || n < 0 || n >= ac_player_flag_count(bank)) return;
    size_t o = ac_player_offset(s, p) + player_flag_base(bank) + n / 8;
    uint8_t b = ac_u8(s, o);
    ac_w8(s, o, on ? b | 1 << (n % 8) : b & ~(1 << (n % 8)));
}
int ac_get_perfect_days(const ac_save_t *s)
{
    return ac_is_gc(s) ? 0 : (int8_t)ac_u8(s, 0x683C6);
}
void ac_set_perfect_days(ac_save_t *s, int v)
{
    if (!ac_is_gc(s)) ac_w8(s, 0x683C6, (uint8_t)(int8_t)v);
}
/* dSaveTownInfo_c::mMoneyTreeDates: four dYMD_c at 0x683A6. canRollMoneyTree compares them with today. */
void ac_reset_money_tree(ac_save_t *s)
{
    if (ac_is_gc(s)) return;
    for (int i = 0; i < 16; i++)
        ac_w8(s, 0x683A6 + i, 0);
}
int ac_money_tree_used(const ac_save_t *s, int p)
{
    return !ac_is_gc(s) && p >= 0 && p < 4 && ac_u16(s, 0x683A6 + p * 4) != 0;
}
/* dSaveTimeOffset_c::mOffset (0x632E0): the game clock's offset from the console clock, in OSTime ticks. */
#define AC_TICKS_PER_SEC 60750000LL
int64_t ac_get_clock_offset(const ac_save_t *s)
{
    if (ac_is_gc(s)) return 0;
    uint64_t v = ((uint64_t)ac_u32(s, 0x632E0) << 32) | ac_u32(s, 0x632E4);
    return (int64_t)v / AC_TICKS_PER_SEC;
}
void ac_set_clock_offset(ac_save_t *s, int64_t secs)
{
    if (ac_is_gc(s)) return;
    uint64_t v = (uint64_t)(secs * AC_TICKS_PER_SEC);
    ac_w32(s, 0x632E0, (uint32_t)(v >> 32));
    ac_w32(s, 0x632E4, (uint32_t)v);
}
/* dSaveVisitorNpc_c::mDays (0x683D8): a dVisitor_e per weekday, Sunday first. */
int ac_get_visitor(const ac_save_t *s, int wday)
{
    return (ac_is_gc(s) || wday < 0 || wday > 6) ? 0 : ac_u8(s, 0x683D8 + wday);
}
void ac_set_visitor(ac_save_t *s, int wday, int v)
{
    if (!ac_is_gc(s) && wday >= 0 && wday <= 6) ac_w8(s, 0x683D8 + wday, v & 0xFF);
}
/* Leader of the Bug-Off (dBugOff_c at 0x634F0, mScore[0] at +0x1F0) and of the fishing tourney (dEvFishing_c at
 * 0x632F0, mSize[0] at +0x1F0, tenths of an inch). */
int ac_get_bugoff_score(const ac_save_t *s)
{
    return ac_is_gc(s) ? 0 : (int)ac_u32(s, 0x634F0 + 0x1F0);
}
void ac_set_bugoff_score(ac_save_t *s, int v)
{
    if (!ac_is_gc(s)) ac_w32(s, 0x634F0 + 0x1F0, (uint32_t)v);
}
int ac_get_fishing_size(const ac_save_t *s)
{
    return ac_is_gc(s) ? 0 : (int)ac_u32(s, 0x632F0 + 0x1F0);
}
void ac_set_fishing_size(ac_save_t *s, int v)
{
    if (!ac_is_gc(s)) ac_w32(s, 0x632F0 + 0x1F0, (uint32_t)v);
}
int ac_get_public_works_days(const ac_save_t *s)
{
    return ac_is_gc(s) ? 0 : ac_u8(s, 0x735CB);
}
void ac_set_public_works_days(ac_save_t *s, int v)
{
    if (!ac_is_gc(s)) ac_w8(s, 0x735CB, v & 0xFF);
}
int ac_get_house_variant(const ac_save_t *s)
{
    return ac_is_gc(s) ? 0 : ac_u8(s, 0x5EB00);
}
void ac_set_house_variant(ac_save_t *s, int v)
{
    if (!ac_is_gc(s)) ac_w8(s, 0x5EB00, v > 4 ? 4 : v < 0 ? 0 : v);
}
int ac_get_gate_style(const ac_save_t *s)
{
    return ac_is_gc(s) ? 0 : ac_u8(s, 0x5EAE0);
}
void ac_set_gate_style(ac_save_t *s, int v)
{
    if (!ac_is_gc(s)) ac_w8(s, 0x5EAE0, v > 2 ? 2 : v);
}
void ac_clear_sold_out_flags(ac_save_t *s)
{
    if (ac_is_gc(s)) return;
    for (int i = 0; i < 36; i++)
        ac_w8(s, 0x630CA + i * 4, 0);
}

uint16_t ac_town_item(const ac_save_t *s, int i)
{
    return ac_u16(s, ac_soff(s, s->prof.town_data_offset) + i * 2);
}
void ac_set_town_item(ac_save_t *s, int i, uint32_t v)
{
    if (i >= 0 && i < s->prof.town_item_count) ac_w16(s, ac_soff(s, s->prof.town_data_offset) + i * 2, v);
}
uint16_t ac_acre(const ac_save_t *s, int i)
{
    return ac_u16(s, ac_soff(s, s->prof.acre_data_offset) + i * 2);
}
void ac_set_acre(ac_save_t *s, int i, uint32_t v)
{
    if (i >= 0 && i < s->prof.acre_count) ac_w16(s, ac_soff(s, s->prof.acre_data_offset) + i * 2, v);
}
int ac_get_grass(const ac_save_t *s, int i)
{
    return ac_is_gc(s) ? 0 : ac_u8(s, ac_soff(s, s->prof.grass_data_offset) + i);
}
void ac_set_grass(ac_save_t *s, int i, int v)
{
    if (!ac_is_gc(s) && i >= 0 && i < s->prof.grass_data_size) ac_w8(s, ac_soff(s, s->prof.grass_data_offset) + i, v);
}

int ac_town_tile_index(int x, int y)
{
    return ((y / 16) * 5 + x / 16) * 256 + (y % 16) * 16 + x % 16;
}
int ac_grass_index(int x, int y)
{
    int lx = x % 16, ly = y % 16;
    return ((y / 16) * 5 + x / 16) * 256 + ((ly / 4) * 2 + lx / 8) * 32 + (ly % 4) * 8 + lx % 8;
}

/* the tasks of ACToolkit 1.3's town editor, with its item ranges */
int ac_town_task(ac_save_t *s, int task)
{
    if (!ac_is_accf(s)) return 0;
    int n = 0;
    for (int i = 0; i < s->prof.town_item_count; i++) {
        int c = ac_town_item(s, i), to = -1;
        switch (task) {
        case TASK_REMOVE_ITEMS:
            if (c >= 0x9000 && c <= 0xCF54) to = 0xFFF1;
            break;
        case TASK_REMOVE_TREES:
            if (c >= 0x0001 && c <= 0x0056) to = 0xFFF1;
            break;
        case TASK_REMOVE_FLOWERS:
            if (c >= 0x009E && c <= 0x00DD) to = 0xFFF1;
            break;
        case TASK_REMOVE_ROCKS:
            if (c >= 0x005B && c <= 0x0073) to = 0xFFF1;
            break;
        case TASK_REMOVE_PATTERNS:
            if (c >= 0x0074 && c <= 0x0093) to = 0xFFF1;
            break;
        case TASK_REMOVE_WEEDS:
            if ((c >= 0x0057 && c <= 0x005A) || (c >= 0x00DE && c <= 0x00E1)) to = 0xFFF1;
            break;
        case TASK_REVIVE_FLOWERS:
            if (c >= 0x00BE && c <= 0x00DD) to = c - 0x20;
            break;                 /* wilted -> healthy */
        case TASK_REPLENISH_FRUIT: /* a fruit tree with 0-2 fruit -> full */
            if ((c >= 0x1D && c <= 0x1F) || (c >= 0x25 && c <= 0x27) || (c >= 0x2D && c <= 0x2F) ||
                (c >= 0x35 && c <= 0x37) || (c >= 0x3D && c <= 0x3F) || (c >= 0x45 && c <= 0x47))
                to = (c | 7) + 1;
            break;
        }
        if (to < 0) continue;
        if (task == TASK_REMOVE_ITEMS) { /* a removed item is no longer buried */
            int x = (i / 256) % 5 * 16 + i % 16, y = (i / 256) / 5 * 16 + (i % 256) / 16;
            if (ac_is_buried(s, x, y % 16, (y / 16) * 5 + x / 16))
                ac_toggle_buried(s, x, y % 16, (y / 16) * 5 + x / 16);
        }
        ac_set_town_item(s, i, to);
        n++;
    }
    return n;
}

bool ac_export_town_layout(const ac_save_t *s, uint8_t *o)
{
    if (!ac_is_accf(s)) return false;
    for (int y = 0; y < 80; y++)
        for (int x = 0; x < 80; x++)
            *o++ = ac_get_grass(s, ac_grass_index(x, y));
    for (int b = 0; b < AC_BUILDING_COUNT; b++) {
        int x, y;
        ac_get_building(s, b, &x, &y);
        *o++ = x, *o++ = y;
    }
    for (int b = 0; b < AC_SIGN_COUNT; b++) {
        int x, y;
        ac_get_sign(s, b, &x, &y);
        *o++ = x, *o++ = y;
    }
    for (int w = 0; w < 400; w++) {
        int v = ac_u16(s, 0x6B676 + w * 2);
        *o++ = v >> 8, *o++ = v;
    }
    for (int y = 0; y < 80; y++)
        for (int x = 0; x < 80; x++) {
            int v = ac_town_item(s, ac_town_tile_index(x, y));
            *o++ = v >> 8, *o++ = v;
        }
    return true;
}

bool ac_import_town_layout(ac_save_t *s, const uint8_t *in)
{
    if (!ac_is_accf(s)) return false;
    for (int y = 0; y < 80; y++)
        for (int x = 0; x < 80; x++)
            ac_set_grass(s, ac_grass_index(x, y), *in++);
    for (int b = 0; b < AC_BUILDING_COUNT; b++, in += 2)
        ac_set_building(s, b, in[0], in[1]);
    for (int b = 0; b < AC_SIGN_COUNT; b++, in += 2)
        ac_set_sign(s, b, in[0], in[1]);
    for (int w = 0; w < 400; w++, in += 2)
        ac_w16(s, 0x6B676 + w * 2, in[0] << 8 | in[1]);
    for (int y = 0; y < 80; y++)
        for (int x = 0; x < 80; x++, in += 2)
            ac_set_town_item(s, ac_town_tile_index(x, y), in[0] << 8 | in[1]);
    return true;
}

/* buildings 0-32 at 0x5EB0A, Pave (33) at 0x5EB90, the bus stop (34) at 0x5EB8A; coordinates carry a +0x10 offset */
static size_t building_off(int id)
{
    return id < 33 ? 0x5EB0A + id * 2 : id == 33 ? 0x5EB90 : 0x5EB8A;
}

void ac_get_building(const ac_save_t *s, int id, int *x, int *y)
{
    *x = *y = 0;
    if (ac_is_gc(s) || id < 0 || id >= AC_BUILDING_COUNT) return;
    *x = ac_u8(s, building_off(id)), *y = ac_u8(s, building_off(id) + 1);
}
void ac_set_building(ac_save_t *s, int id, int x, int y)
{
    if (ac_is_gc(s) || id < 0 || id >= AC_BUILDING_COUNT) return;
    ac_w8(s, building_off(id), x & 0xFF);
    ac_w8(s, building_off(id) + 1, y & 0xFF);
}
void ac_get_sign(const ac_save_t *s, int id, int *x, int *y)
{
    *x = *y = 0;
    if (ac_is_gc(s) || id < 0 || id >= AC_SIGN_COUNT) return;
    *x = ac_u8(s, 0x5EB92 + id * 2), *y = ac_u8(s, 0x5EB92 + id * 2 + 1);
}
void ac_set_sign(ac_save_t *s, int id, int x, int y)
{
    if (ac_is_gc(s) || id < 0 || id >= AC_SIGN_COUNT) return;
    ac_w8(s, 0x5EB92 + id * 2, x & 0xFF);
    ac_w8(s, 0x5EB92 + id * 2 + 1, y & 0xFF);
}

/* the buried bitmap: one u16 per tile row (16 per acre, 25 acres), bit N = column N */
bool ac_is_buried(const ac_save_t *s, int col, int row, int acre)
{
    if (ac_is_gc(s)) return false;
    int w = (row % 16) + acre * 16;
    return w >= 0 && w < 400 && (ac_u16(s, 0x6B676 + w * 2) & (1 << (col % 16)));
}
void ac_toggle_buried(ac_save_t *s, int col, int row, int acre)
{
    if (ac_is_gc(s)) return;
    int w = (row % 16) + acre * 16;
    if (w < 0 || w >= 400) return;
    ac_w16(s, 0x6B676 + w * 2, ac_u16(s, 0x6B676 + w * 2) ^ (1 << (col % 16)));
}

/* ====================================================================== inventory */

static int get_u16s(const ac_save_t *s, size_t base, int count, int stride, uint16_t *out)
{
    for (int i = 0; i < count; i++)
        out[i] = ac_u16(s, base + i * stride);
    return count;
}
static void set_u16s(ac_save_t *s, size_t base, int count, int stride, const uint16_t *items, int n, uint16_t empty)
{
    for (int i = 0; i < count; i++)
        ac_w16(s, base + i * stride, i < n ? items[i] : empty);
}

int ac_get_pockets(const ac_save_t *s, int p, uint16_t *out)
{
    return get_u16s(s, ac_player_offset(s, p) + s->prof.p_pockets, s->prof.p_pockets_count, 2, out);
}
void ac_set_pockets(ac_save_t *s, int p, const uint16_t *items, int n)
{
    set_u16s(s, ac_player_offset(s, p) + s->prof.p_pockets, s->prof.p_pockets_count, 2, items, n, s->prof.empty_item);
}
int ac_get_drawers(const ac_save_t *s, int p, uint16_t *out)
{
    return ac_is_gc(s) ? 0 : get_u16s(s, 0x1F3038 + p * 0x140, 160, 2, out);
}
void ac_set_drawers(ac_save_t *s, int p, const uint16_t *items, int n)
{
    if (!ac_is_gc(s)) set_u16s(s, 0x1F3038 + p * 0x140, 160, 2, items, n, 0xFFF1);
}
int ac_get_lost_found(const ac_save_t *s, uint16_t *out)
{
    if (ac_is_gc(s)) {
        if (!s->prof.lost_found_offset) return 0;
        return get_u16s(s, ac_soff(s, s->prof.lost_found_offset),
                        s->prof.lost_found_count ? s->prof.lost_found_count : 20, 2, out);
    }
    return get_u16s(s, 0x72DDA, 12, 2, out);
}
void ac_set_lost_found(ac_save_t *s, const uint16_t *items, int n)
{
    if (ac_is_gc(s)) {
        if (s->prof.lost_found_offset)
            set_u16s(s, ac_soff(s, s->prof.lost_found_offset), s->prof.lost_found_count ? s->prof.lost_found_count : 20,
                     2, items, n, 0);
        return;
    }
    set_u16s(s, 0x72DDA, 12, 2, items, n, 0xFFF1);
}
int ac_get_recycle_bin(const ac_save_t *s, uint16_t *out)
{
    return ac_is_gc(s) ? 0 : get_u16s(s, 0x72DF2, 12, 2, out);
}
void ac_set_recycle_bin(ac_save_t *s, const uint16_t *items, int n)
{
    if (!ac_is_gc(s)) set_u16s(s, 0x72DF2, 12, 2, items, n, 0xFFF1);
}
int ac_get_nook_items(const ac_save_t *s, uint16_t *out)
{
    if (ac_is_gc(s)) {
        if (!s->prof.nook_items_offset) return 0;
        return get_u16s(s, ac_soff(s, s->prof.nook_items_offset),
                        s->prof.nook_item_count ? s->prof.nook_item_count : 39,
                        s->prof.nook_item_stride ? s->prof.nook_item_stride : 2, out);
    }
    return get_u16s(s, 0x630C8, 36, 4, out);
}
void ac_set_nook_items(ac_save_t *s, const uint16_t *items, int n)
{
    if (ac_is_gc(s)) {
        if (s->prof.nook_items_offset)
            set_u16s(s, ac_soff(s, s->prof.nook_items_offset), s->prof.nook_item_count ? s->prof.nook_item_count : 39,
                     s->prof.nook_item_stride ? s->prof.nook_item_stride : 2, items, n, 0);
        return;
    }
    set_u16s(s, 0x630C8, 36, 4, items, n, 0xFFF1);
}

/* ====================================================================== houses */


int ac_house_room_size(const ac_save_t *s)
{
    int n = s->prof.room_stride / 2;
    return n > 256 ? 256 : n;
}

/* ACCF rooms are not packed after a header: floor f starts at f * room_stride and holds two 16x16 halves
 * (room = f * 2 + half), as the Linux house editor reads them */
static size_t room_base(const ac_save_t *s, int house, int room)
{
    size_t h = ac_soff(s, s->prof.house_start) + (size_t)house * s->prof.house_stride;
    if (ac_is_accf(s)) return h + (size_t)(room / 2) * s->prof.room_stride + (room % 2) * 0x200;
    return h + s->prof.room_start + (size_t)room * s->prof.room_stride;
}

static bool room_ok(const ac_save_t *s, int house, int room)
{
    return s->prof.house_start && house >= 0 && house < s->prof.house_count && room >= 0 && room < s->prof.room_count;
}

int ac_get_house_room(const ac_save_t *s, int house, int room, uint16_t *out)
{
    if (!room_ok(s, house, room)) return 0;
    return get_u16s(s, room_base(s, house, room), ac_house_room_size(s), 2, out);
}
void ac_set_house_room(ac_save_t *s, int house, int room, const uint16_t *items, int n)
{
    if (!room_ok(s, house, room)) return;
    for (int i = 0; i < ac_house_room_size(s) && i < n; i++)
        ac_w16(s, room_base(s, house, room) + i * 2, items[i]);
}

/* ====================================================================== catalog */

static void catalog_bit(int code, int *byte_off, int *mask)
{
    int index = (code - 0x9000) / 4;
    *byte_off = index >> 3;
    *mask = 1 << ((index & 0xF) % 8);
}

int ac_catalog_total(const ac_save_t *s, int p, int a, int b)
{
    if (ac_is_gc(s)) return 0;
    size_t base = 0x841A + ac_player_offset(s, p);
    int n = 0, bo, m;
    for (int c = a; c <= b; c += 4) {
        catalog_bit(c, &bo, &m);
        if (ac_u8(s, base + bo) & m) n++;
    }
    return n;
}
void ac_fill_catalog(ac_save_t *s, int p, int a, int b)
{
    if (ac_is_gc(s)) return;
    size_t base = 0x841A + ac_player_offset(s, p);
    int bo, m;
    for (int c = a; c <= b; c += 4) {
        catalog_bit(c, &bo, &m);
        ac_w8(s, base + bo, ac_u8(s, base + bo) | m);
    }
}

static int enc_mask(int off)
{
    for (unsigned i = 0; i < sizeof(GC_ENC) / sizeof(GC_ENC[0]); i++)
        if (GC_ENC[i].off == off) return GC_ENC[i].mask;
    return -1;
}

void ac_fill_gc_catalog(ac_save_t *s, int p)
{
    if (!ac_is_gc(s) || p < 0 || p >= s->prof.player_count) return;
    size_t po = ac_player_offset(s, p);
    for (unsigned r = 0; r < sizeof(GC_CAT) / sizeof(GC_CAT[0]); r++) {
        if (!strcmp(GC_CAT[r].name, "music")) continue;
        for (int i = 0; i < GC_CAT[r].size; i++) {
            size_t addr = po + GC_CAT[r].off + i;
            int m = enc_mask(GC_CAT[r].off + i);
            if (m == 0) continue;
            if (m > 0)
                ac_w8(s, addr, ac_u8(s, addr) | m);
            else
                ac_w8(s, addr, 0xFF);
        }
    }
    s->modified = true;
}
void ac_fill_gc_music(ac_save_t *s, int p)
{
    if (!ac_is_gc(s) || p < 0 || p >= s->prof.player_count) return;
    for (int i = 0; i < 8; i++)
        ac_w8(s, ac_player_offset(s, p) + 0x11D4 + i, 0xFF);
}
int ac_gc_catalog_total(const ac_save_t *s, int p)
{
    if (!ac_is_gc(s) || p < 0 || p >= s->prof.player_count) return 0;
    size_t po = ac_player_offset(s, p);
    int total = 0;
    for (unsigned r = 0; r < sizeof(GC_CAT) / sizeof(GC_CAT[0]); r++)
        for (int i = 0; i < GC_CAT[r].size; i++) {
            int v = ac_u8(s, po + GC_CAT[r].off + i), m = enc_mask(GC_CAT[r].off + i);
            if (m >= 0) v &= m;
            total += __builtin_popcount(v);
        }
    return total;
}

/* ====================================================================== villagers */

int ac_villager_count(const ac_save_t *s)
{
    return s->prof.villager_count;
}

static size_t villager_off(const ac_save_t *s, int slot)
{
    if (slot < 0 || slot >= s->prof.villager_count) slot = 0;
    /* the islander is not after the town's 15 (that is the native fruit and campsite data) but in the island */
    if (ac_is_gc(s) && slot >= 15 && ac_island_count(s)) return island_field(s, slot - 15, 0xF00, 0xF20);
    return ac_soff(s, s->prof.villager_start) + (size_t)slot * s->prof.villager_stride;
}

bool ac_slot_occupied(const ac_save_t *s, int slot)
{
    size_t base = villager_off(s, slot);
    if (ac_is_gc(s)) return ac_u16(s, base + s->prof.v_id) != 0;
    if (ac_u8(s, base + s->prof.v_exists) != 0) return true;
    /* ACCF "moved in, model not built yet": the exists byte is 0 but the ID is set; the game still shows them */
    return ac_u16(s, base + s->prof.v_id) != 0;
}

int ac_get_resident_id(const ac_save_t *s, int slot)
{
    return ac_slot_occupied(s, slot) ? ac_u16(s, villager_off(s, slot) + s->prof.v_id) : 0xFFFF;
}

void ac_set_resident_id(ac_save_t *s, int slot, int npc_id)
{
    if (slot < 0 || slot >= s->prof.villager_count || npc_id < 0 || npc_id > 0xFFFF) return;
    size_t base = villager_off(s, slot);
    if (ac_is_gc(s)) {
        ac_w16(s, base + s->prof.v_id, npc_id == 0xFFFF ? 0 : npc_id);
        return;
    }
    if (npc_id == 0xFFFF) {
        ac_w8(s, base + s->prof.v_exists, 0);
        ac_w16(s, base + s->prof.v_id, 0);
        if (s->prof.v_id2 >= 0) ac_w16(s, base + s->prof.v_id2, 0);
    } else {
        /* the per-slot model block is left alone: zeroing it makes the game draw a glitched face */
        ac_w8(s, base + s->prof.v_exists, 0x10);
        ac_w16(s, base + s->prof.v_id, npc_id);
        if (s->prof.v_id2 >= 0) ac_w16(s, base + s->prof.v_id2, npc_id);
    }
}

/* offsets inside a 408-byte pack.bin entry and inside an ACCF villager slot */
enum {
    PK_SHIRT = 0x02,
    PK_FLOOR = 0x04,
    PK_WALL = 0x06,
    PK_UMBRELLA = 0x08,
    PK_FURNITURE = 0x0A,
    PK_KK = 0x20,
    PK_NAMES = 0x22,
    PK_CATCH = 0xB2,
    PK_TAIL = 0x18E,
    PK_PERS = 0x196
};
/* the first of the villager's worn / held items: the shirt the game actually draws */
#define VO_WEAR 0x2FFA
/* what the villager has now (the pack entry's own copies are only the defaults), as NPC_Tool 0.4b reads them: three
 * gift furniture slots, then the wallpaper and the flooring the house shows */
enum { VO_GIFTS = 0x2FFC, VO_CUR_WALL = 0x3004, VO_CUR_FLOOR = 0x3006, VO_STATE = 0x3030 };
/* names: 7 languages (JPN, US, GER, ITA, FRA, SPA, UK) of 9 UTF-16 chars, US first used; birthday month, day */
enum {
    VO_NAMES = 0x1858,
    VO_LANG_NAMES = 0x1846,
    VO_CATCH = 0x18EC,
    VO_TAIL = 0x19B2,
    VO_NAMES2 = 0x2278,
    VO_BMONTH = 0x19B3,
    VO_BDAY = 0x19B4
};

bool ac_write_villager_template(ac_save_t *s, int slot, int npc_id, const uint8_t *pk, size_t n)
{
    if (ac_is_gc(s) || npc_id < 0 || npc_id > 0xFFFF || n < 0x198 || slot < 0 || slot >= s->prof.villager_count)
        return false;
    size_t base = villager_off(s, slot);
    if (!ac_in_range(s, base + VO_NAMES2, 8 * 18)) return false;
    const ac_profile_t *pr = &s->prof;
    /* exists = 0 ("moving in"): the game rebuilds the model from the ID on the next load */
    ac_w8(s, base + pr->v_exists, 0);
    ac_w16(s, base + pr->v_id, npc_id);
    if (pr->v_id2 >= 0) ac_w16(s, base + pr->v_id2, npc_id);
    /* names: save[0..6] = pack[1..7], save[7] = the first 18 bytes of pack's catchphrase 0 */
    memcpy(s->data + base + VO_NAMES, pk + PK_NAMES + 18, 18 * 7);
    memcpy(s->data + base + VO_NAMES + 18 * 7, pk + PK_CATCH, 18);
    /* nine catchphrases, shifted past pack's Japanese one */
    memcpy(s->data + base + VO_CATCH, pk + PK_CATCH + 22, 9 * 22);
    /* species, birthday, favourites, personality nibble, starter flag */
    memcpy(s->data + base + VO_TAIL, pk + PK_TAIL, 10);
    /* the secondary name array the game shows names from, verbatim */
    memcpy(s->data + base + VO_NAMES2, pk + PK_NAMES, 8 * 18);
    if (pr->v_shirt >= 0) memcpy(s->data + base + pr->v_shirt, pk + PK_SHIRT, 2);
    memcpy(s->data + base + VO_WEAR, pk + PK_SHIRT, 2);
    if (pr->v_carpet >= 0) memcpy(s->data + base + pr->v_carpet, pk + PK_FLOOR, 2);
    if (pr->v_wallpaper >= 0) memcpy(s->data + base + pr->v_wallpaper, pk + PK_WALL, 2);
    /* the house shows the current wallpaper and flooring, and the old resident's gifts must go (NPC_Tool does both) */
    memcpy(s->data + base + VO_CUR_WALL, pk + PK_WALL, 2);
    memcpy(s->data + base + VO_CUR_FLOOR, pk + PK_FLOOR, 2);
    for (int i = 0; i < 3; i++)
        ac_w16(s, base + VO_GIFTS + i * 2, 0xFFF1);
    if (pr->v_umbrella >= 0) memcpy(s->data + base + pr->v_umbrella, pk + PK_UMBRELLA, 2);
    if (pr->v_furniture >= 0) memcpy(s->data + base + pr->v_furniture, pk + PK_FURNITURE, 22);
    if (pr->v_kk_song >= 0) memcpy(s->data + base + pr->v_kk_song, pk + PK_KK, 2);
    int pers = (pk[PK_PERS] >> 4) & 0xF;
    if (pers <= 5) ac_w8(s, base + pr->v_personality, pers);
    s->modified = true;
    return true;
}

bool ac_write_villager_model(ac_save_t *s, int slot, const uint8_t *model)
{
    if (ac_is_gc(s) || slot < 0 || slot >= s->prof.villager_count || !model || memcmp(model + 5, "bres", 4))
        return false;
    size_t base = villager_off(s, slot);
    if (!ac_in_range(s, base, 0x1824)) return false;
    memcpy(s->data + base, model, 0x1824);
    /* the block ends in a CRC32 (DLC seed) of the rest, which the game checks: the Deluxe mod's blocks carry a wrong
     * one, and a villager whose model fails it is drawn with broken palettes and textures */
    ac_w32(s, base + 0x1820, crc_stream(s, base, base + 0x1820, CRC_SEED_DLC));
    s->modified = true;
    return true;
}

int ac_get_villager_personality(const ac_save_t *s, int slot)
{
    return ac_u8(s, villager_off(s, slot) + s->prof.v_personality);
}
void ac_set_villager_personality(ac_save_t *s, int slot, int v)
{
    if (v >= 0 && v <= 5) ac_w8(s, villager_off(s, slot) + s->prof.v_personality, v);
}

void ac_get_villager_catchphrase(const ac_save_t *s, int slot, char *out, size_t n)
{
    size_t off = villager_off(s, slot) + s->prof.v_catchphrase;
    if (ac_is_gc(s))
        ac_read_gc_string(s, off, s->prof.v_catchphrase_max, out, n);
    else
        ac_read_utf16(s, off, 22, out, n);
}
void ac_set_villager_catchphrase(ac_save_t *s, int slot, const char *text)
{
    size_t off = villager_off(s, slot) + s->prof.v_catchphrase;
    if (ac_is_gc(s))
        ac_write_gc_string(s, off, text, s->prof.v_catchphrase_max);
    else
        ac_write_utf16(s, off, text, 10, 22);
}

static int vfield(const ac_save_t *s, int field)
{
    const ac_profile_t *p = &s->prof;
    switch (field) {
    case 0:
        return p->v_shirt;
    case 1:
        return p->v_umbrella;
    case 2:
        return p->v_wallpaper;
    case 3:
        return p->v_carpet;
    default:
        return p->v_kk_song;
    }
}
int ac_get_villager_item(const ac_save_t *s, int slot, int field)
{
    int o = vfield(s, field);
    return o < 0 ? -1 : ac_u16(s, villager_off(s, slot) + o);
}
void ac_set_villager_item(ac_save_t *s, int slot, int field, int v)
{
    int o = vfield(s, field);
    if (o >= 0) ac_w16(s, villager_off(s, slot) + o, v);
    if (!ac_is_accf(s)) return;
    /* what the villager is wearing, and what the house shows: the fields above are only the defaults */
    int cur = field == 0 ? VO_WEAR : field == 2 ? VO_CUR_WALL : field == 3 ? VO_CUR_FLOOR : -1;
    if (cur >= 0 && ac_in_range(s, villager_off(s, slot) + cur, 2)) ac_w16(s, villager_off(s, slot) + cur, v);
}

int ac_get_villager_held(const ac_save_t *s, int slot)
{
    return ac_is_accf(s) ? ac_u16(s, villager_off(s, slot) + 0x3008) : -1;
}
void ac_set_villager_held(ac_save_t *s, int slot, int v)
{
    if (ac_is_accf(s)) ac_w16(s, villager_off(s, slot) + 0x3008, v);
}
bool ac_get_villager_moving_out(const ac_save_t *s, int slot)
{
    if (!ac_is_accf(s)) return false;
    int st = ac_u8(s, villager_off(s, slot) + VO_STATE);
    return (st & 0x80) && !(st & 0x40); /* dAnimal_c::isMovingOut: moving, and not moving in */
}
void ac_set_villager_moving_out(ac_save_t *s, int slot, bool on)
{
    if (!ac_is_accf(s)) return;
    int st = ac_u8(s, villager_off(s, slot) + VO_STATE);
    ac_w8(s, villager_off(s, slot) + VO_STATE, on ? (st | 0x80) & ~0x40 : st & ~0xC0); /* setMovingOut / clearMoving */
}
/* dPersonalID_c's == : the town (id, name, region) and the player (id, name) */
static bool same_person(const ac_save_t *s, size_t a, size_t b)
{
    for (int i = 0; i < 0x15; i++)
        if (ac_u8(s, a + i) != ac_u8(s, b + i)) return false;
    for (int i = 0; i < 0x14; i++)
        if (ac_u8(s, a + 0x16 + i) != ac_u8(s, b + 0x16 + i)) return false;
    return true;
}
int ac_villager_memory_of(const ac_save_t *s, int slot, int player)
{
    if (!ac_is_accf(s) || !ac_player_exists((ac_save_t *)s, player)) return -1;
    size_t pid = ac_player_offset(s, player) + 0x7EE2, v = villager_off(s, slot);
    if (!ac_in_range(s, v + 0x2324, 16 * 0x8C)) return -1;
    for (int i = 0; i < 16; i++)
        if (same_person(s, v + 0x2324 + i * 0x8C + 0x0C, pid)) return i;
    return -1;
}
int ac_get_villager_friendship(const ac_save_t *s, int slot, int player, int *value)
{
    int m = ac_villager_memory_of(s, slot, player);
    if (m >= 0 && value) *value = (int8_t)ac_u8(s, villager_off(s, slot) + 0x2324 + m * 0x8C + 0x88);
    return m;
}
void ac_set_villager_friendship(ac_save_t *s, int slot, int player, int value)
{
    int m = ac_villager_memory_of(s, slot, player);
    if (m >= 0)
        ac_w8(s, villager_off(s, slot) + 0x2324 + m * 0x8C + 0x88,
              (uint8_t)(int8_t)(value > 127    ? 127
                                : value < -128 ? -128
                                               : value));
}

int ac_get_villager_gifts(const ac_save_t *s, int slot, uint16_t out[4])
{
    return ac_is_accf(s) ? get_u16s(s, villager_off(s, slot) + VO_GIFTS, 4, 2, out) : 0;
}
void ac_set_villager_gifts(ac_save_t *s, int slot, const uint16_t items[4])
{
    if (!ac_is_accf(s)) return;
    for (int i = 0; i < 4; i++)
        ac_w16(s, villager_off(s, slot) + VO_GIFTS + i * 2, items[i]);
}

bool ac_get_villager_birthday(const ac_save_t *s, int slot, int *month, int *day)
{
    if (!ac_is_accf(s)) return false;
    *month = ac_u8(s, villager_off(s, slot) + VO_BMONTH);
    *day = ac_u8(s, villager_off(s, slot) + VO_BDAY);
    return true;
}
void ac_set_villager_birthday(ac_save_t *s, int slot, int month, int day)
{
    if (!ac_is_accf(s) || month < 1 || month > 12 || day < 1 || day > 31) return;
    ac_w8(s, villager_off(s, slot) + VO_BMONTH, month);
    ac_w8(s, villager_off(s, slot) + VO_BDAY, day);
}

void ac_get_villager_name(const ac_save_t *s, int slot, char *out, size_t n)
{
    if (!ac_is_accf(s)) {
        if (n) out[0] = 0;
        return;
    }
    ac_read_utf16(s, villager_off(s, slot) + VO_NAMES, 18, out, n);
}
/* NPC_Tool's rename: every language's name that matches the US one changes, with its copy in the second name array */
void ac_set_villager_name(ac_save_t *s, int slot, const char *name)
{
    if (!ac_is_accf(s) || !name[0]) return;
    size_t b = villager_off(s, slot);
    if (!ac_in_range(s, b + VO_NAMES2, 8 * 18)) return;
    uint8_t old[18];
    memcpy(old, s->data + b + VO_NAMES, 18);
    for (int i = 0; i < 7; i++) {
        size_t o = b + VO_LANG_NAMES + i * 18;
        if (memcmp(s->data + o, old, 18)) continue;
        ac_write_utf16(s, o, name, 8, 18);
        ac_write_utf16(s, b + VO_NAMES2 + i * 18, name, 8, 18);
    }
}

/* 0 living here, 0xC0 just moved in, 0x80 frozen (gone, kept for the move-back), as NPC_Tool's town summary says */
int ac_get_villager_state(const ac_save_t *s, int slot)
{
    return ac_is_accf(s) ? ac_u8(s, villager_off(s, slot) + VO_STATE) : -1;
}
int ac_get_villager_furniture(const ac_save_t *s, int slot, uint16_t out[11])
{
    if (s->prof.v_furniture < 0) return 0;
    return get_u16s(s, villager_off(s, slot) + s->prof.v_furniture, 11, 2, out);
}
void ac_set_villager_furniture(ac_save_t *s, int slot, const uint16_t items[11])
{
    if (s->prof.v_furniture < 0) return;
    for (int i = 0; i < 11; i++)
        ac_w16(s, villager_off(s, slot) + s->prof.v_furniture + i * 2, items[i]);
}
bool ac_supports_villager_room(const ac_save_t *s)
{
    return s->prof.v_furniture >= 0;
}

/* ====================================================================== stalk market */

uint32_t ac_get_turnip_buy(const ac_save_t *s)
{
    size_t b = ac_soff(s, s->prof.stalk_base) + s->prof.stalk_buy_offset;
    return ac_is_gc(s) ? ac_u16(s, b) : ac_u32(s, b);
}
void ac_set_turnip_buy(ac_save_t *s, uint32_t v)
{
    size_t b = ac_soff(s, s->prof.stalk_base) + s->prof.stalk_buy_offset;
    if (ac_is_gc(s))
        ac_w16(s, b, umin(v, 0xFFFF));
    else
        ac_w32(s, b, v);
}
int ac_get_turnip_sell(const ac_save_t *s, uint32_t *out)
{
    size_t b = ac_soff(s, s->prof.stalk_base) + s->prof.stalk_sell_offset;
    for (int i = 0; i < s->prof.stalk_sell_count; i++)
        out[i] = ac_is_gc(s) ? ac_u16(s, b + i * 2) : ac_u32(s, b + i * 4);
    return s->prof.stalk_sell_count;
}
void ac_set_turnip_sell(ac_save_t *s, const uint32_t *prices, int n)
{
    if (n != s->prof.stalk_sell_count) return;
    size_t b = ac_soff(s, s->prof.stalk_base) + s->prof.stalk_sell_offset;
    for (int i = 0; i < n; i++) {
        if (ac_is_gc(s))
            ac_w16(s, b + i * 2, umin(prices[i], 0xFFFF));
        else
            ac_w32(s, b + i * 4, prices[i]);
    }
}
int ac_get_turnip_pattern(const ac_save_t *s)
{
    size_t b = ac_soff(s, s->prof.stalk_base) + s->prof.stalk_pattern_offset;
    return ac_is_gc(s) ? ac_u16(s, b) : ac_u32(s, b);
}
bool ac_set_turnip_pattern(ac_save_t *s, int v)
{
    if (v < 0 || v > s->prof.stalk_pattern_max) return false;
    size_t b = ac_soff(s, s->prof.stalk_base) + s->prof.stalk_pattern_offset;
    if (ac_is_gc(s))
        ac_w16(s, b, v);
    else
        ac_w32(s, b, v);
    return true;
}

/* ====================================================================== museum (nibble packed at 0x7352A) */

static const struct {
    int off, size;
} MUS[MUSEUM_KINDS] = {{0, 30}, {30, 32}, {62, 32}, {94, 14}};

int ac_museum_slots(int kind)
{
    return (kind >= 0 && kind < MUSEUM_KINDS) ? MUS[kind].size * 2 : 0;
}

int ac_get_museum(const ac_save_t *s, int kind, uint8_t *out)
{
    if (ac_is_gc(s) || kind < 0 || kind >= MUSEUM_KINDS) return 0;
    for (int i = 0; i < MUS[kind].size; i++) {
        uint8_t b = ac_u8(s, MUSEUM_BASE + MUS[kind].off + i);
        out[i * 2] = b >> 4, out[i * 2 + 1] = b & 0xF;
    }
    return MUS[kind].size * 2;
}
void ac_set_museum(ac_save_t *s, int kind, const uint8_t *v, int n)
{
    if (ac_is_gc(s) || kind < 0 || kind >= MUSEUM_KINDS) return;
    for (int i = 0; i < MUS[kind].size; i++) {
        int hi = i * 2 < n ? v[i * 2] & 0xF : 0, lo = i * 2 + 1 < n ? v[i * 2 + 1] & 0xF : 0;
        ac_w8(s, MUSEUM_BASE + MUS[kind].off + i, hi << 4 | lo);
    }
}
void ac_fill_museum(ac_save_t *s, int player)
{
    if (ac_is_gc(s) || player < 0 || player > 3) return;
    for (int k = 0; k < MUSEUM_KINDS; k++)
        for (int i = 0; i < MUS[k].size; i++)
            ac_w8(s, MUSEUM_BASE + MUS[k].off + i, (player + 1) * 0x11);
}
void ac_clear_museum(ac_save_t *s)
{
    if (ac_is_gc(s)) return;
    for (int i = 0; i < 30 + 32 + 32 + 14; i++)
        ac_w8(s, MUSEUM_BASE + i, 0);
}

int ac_get_encyclopedia_insects(const ac_save_t *s, int p, bool *out)
{
    if (ac_is_gc(s)) return 0;
    size_t base = 0x8465 + ac_player_offset(s, p);
    for (int i = 0; i < 8; i++)
        for (int b = 0; b < 8; b++)
            out[i * 8 + b] = ac_u8(s, base + i) & (1 << b);
    return 64;
}
int ac_get_encyclopedia_fish(const ac_save_t *s, int p, bool *out)
{
    if (ac_is_gc(s)) return 0;
    size_t base = 0x8471 + ac_player_offset(s, p);
    int n = 0;
    for (int b = 4; b < 8; b++)
        out[n++] = ac_u8(s, base) & (1 << b);
    for (int i = 1; i < 8; i++)
        for (int b = 0; b < 8; b++)
            out[n++] = ac_u8(s, base + i) & (1 << b);
    for (int b = 0; b < 4; b++)
        out[n++] = ac_u8(s, base + 8) & (1 << b);
    return n;
}
void ac_fill_encyclopedia(ac_save_t *s, int p)
{
    if (ac_is_gc(s)) return;
    size_t po = ac_player_offset(s, p);
    for (int i = 0; i < 8; i++)
        ac_w8(s, 0x8465 + po + i, 0xFF);
    ac_w8(s, 0x8471 + po, ac_u8(s, 0x8471 + po) | 0xF0);
    for (int i = 1; i < 8; i++)
        ac_w8(s, 0x8471 + po + i, 0xFF);
    ac_w8(s, 0x8479 + po, ac_u8(s, 0x8479 + po) | 0x0F);
}

/* ====================================================================== patterns */

int ac_pattern_sets(const ac_save_t *s)
{
    return ac_is_eplus(s) ? 5 : ac_is_gc(s) ? 4 : 10;
}

int ac_pattern_set_count(const ac_save_t *s, int set)
{
    if (set < 4) return s->prof.pattern_count ? s->prof.pattern_count : 8;
    if (ac_is_gc(s)) return ac_is_eplus(s) && set == 4 ? 4 : 0;
    return set == 4 ? s->prof.villager_count : set == 5 ? 8 : set < 10 ? 64 : 0;
}

const char *ac_pattern_set_name(const ac_save_t *s, int set, char *tmp, size_t n)
{
    char name[40];
    if (set == 4) return ac_is_gc(s) ? "Island flags" : "Villagers";
    if (set == 5) return "Town (Able Sisters)";
    ac_get_player_name(s, set < 4 ? set : set - 6, name, sizeof name);
    snprintf(tmp, n, "%s%s", name[0] ? name : "(empty)", set < 4 ? "" : " - storage");
    return tmp;
}

/* City Folk offsets from PattView 3: 0x86C0 a player, 0x880 a pattern; villager patterns sit 0x19C0 into each
 * villager, the town's 8 at 0x5EC80, and each player's 64 stored ones at 0x74060 + player * 0x22020. */
static size_t pattern_off(const ac_save_t *s, int set, int slot)
{
    if (set < 0 || set >= ac_pattern_sets(s)) set = 0;
    if (slot < 0 || slot >= ac_pattern_set_count(s, set)) slot = 0;
    if (set < 4)
        return ac_soff(s, s->prof.player_start) + (size_t)set * s->prof.player_stride + s->prof.pattern_base +
               (size_t)slot * s->prof.pattern_stride;
    if (set == 4 && ac_is_gc(s)) return island_base(s, slot) + 0xD00; /* e+: each island's flag */
    if (set == 4) return ac_soff(s, s->prof.villager_start) + (size_t)slot * s->prof.villager_stride + 0x19C0;
    if (set == 5) return ac_soff(s, 0x5EC80) + (size_t)slot * 0x880;
    return ac_soff(s, 0x74060) + (size_t)(set - 6) * 0x22020 + (size_t)slot * 0x880;
}

size_t ac_pattern_block(const ac_save_t *s, int set, int slot, size_t *len)
{
    *len = s->prof.pattern_stride;
    return pattern_off(s, set, slot);
}

void ac_get_pattern_title(const ac_save_t *s, int p, int slot, char *out, size_t n)
{
    if (ac_is_gc(s))
        ac_read_gc_string(s, pattern_off(s, p, slot) + s->prof.pat_title, s->prof.pat_title_size, out, n);
    else
        ac_read_utf16(s, pattern_off(s, p, slot) + 0x84C, 32, out, n);
}
void ac_set_pattern_title(ac_save_t *s, int p, int slot, const char *title)
{
    if (ac_is_gc(s))
        ac_write_gc_string(s, pattern_off(s, p, slot) + s->prof.pat_title, title, s->prof.pat_title_size);
    else
        ac_write_utf16(s, pattern_off(s, p, slot) + 0x84C, title, 16, 32);
}
void ac_get_pattern_creator(const ac_save_t *s, int p, int slot, char *out, size_t n)
{
    out[0] = 0;
    if (ac_is_gc(s)) {
        if (s->prof.pat_creator_size)
            ac_read_gc_string(s, pattern_off(s, p, slot) + s->prof.pat_creator, s->prof.pat_creator_size, out, n);
        return;
    }
    ac_read_utf16(s, pattern_off(s, p, slot) + 0x838, 16, out, n);
}
void ac_set_pattern_creator(ac_save_t *s, int p, int slot, const char *name)
{
    if (!ac_is_gc(s)) ac_write_utf16(s, pattern_off(s, p, slot) + 0x838, name, 8, 16);
}
void ac_get_pattern_town(const ac_save_t *s, int p, int slot, char *out, size_t n)
{
    out[0] = 0;
    if (!ac_is_gc(s)) ac_read_utf16(s, pattern_off(s, p, slot) + 0x822, 16, out, n);
}
void ac_set_pattern_town(ac_save_t *s, int p, int slot, const char *name)
{
    if (!ac_is_gc(s)) ac_write_utf16(s, pattern_off(s, p, slot) + 0x822, name, 8, 16);
}
int ac_get_pattern_palette_index(const ac_save_t *s, int p, int slot)
{
    size_t at = pattern_off(s, p, slot) + (ac_is_gc(s) ? (size_t)s->prof.pat_palette : 0x86F);
    return ac_u8(s, at) & 15;
}
void ac_set_pattern_palette_index(ac_save_t *s, int p, int slot, int pal)
{
    size_t at = pattern_off(s, p, slot) + (ac_is_gc(s) ? (size_t)s->prof.pat_palette : 0x86F);
    ac_w8(s, at, pal & 15);
}
/* The games use one of 16 fixed palettes of 15 colours; a pixel value n shows colour n-1 (0 as 1). */
int ac_get_pattern_palette_rgb(const ac_save_t *s, int p, int slot, uint8_t rgb[16][3])
{
    const uint32_t *pal =
        (ac_is_gc(s) ? gc_pattern_palettes : cf_pattern_palettes)[ac_get_pattern_palette_index(s, p, slot)];
    for (int i = 0; i < 16; i++) {
        uint32_t c = pal[i ? i - 1 : 0];
        rgb[i][0] = c >> 16, rgb[i][1] = c >> 8, rgb[i][2] = c;
    }
    return 16;
}

/* GC: raster order, two pixels a byte (high nibble first). ACCF: C4, 8x8 pixel blocks of 32 bytes. */
bool ac_get_pattern_pixels(const ac_save_t *s, int p, int slot, uint8_t px[32][32])
{
    size_t off = pattern_off(s, p, slot) + s->prof.pat_pixels;
    if (!ac_in_range(s, off, 0x200)) return false;
    const uint8_t *r = s->data + off;
    if (ac_is_gc(s)) {
        for (int y = 0; y < 32; y++)
            for (int x = 0; x < 32; x += 2) {
                uint8_t b = *r++;
                px[y][x] = b >> 4, px[y][x + 1] = b & 0xF;
            }
        return true;
    }
    for (int by = 0; by < 4; by++)
        for (int bx = 0; bx < 4; bx++)
            for (int row = 0; row < 8; row++)
                for (int cp = 0; cp < 4; cp++) {
                    uint8_t b = *r++;
                    px[by * 8 + row][bx * 8 + cp * 2] = b >> 4;
                    px[by * 8 + row][bx * 8 + cp * 2 + 1] = b & 0xF;
                }
    return true;
}

bool ac_set_pattern_pixels(ac_save_t *s, int p, int slot, const uint8_t px[32][32])
{
    size_t off = pattern_off(s, p, slot) + s->prof.pat_pixels;
    if (!ac_in_range(s, off, 0x200)) return false;
    uint8_t *w = s->data + off;
    if (ac_is_gc(s)) {
        for (int y = 0; y < 32; y++)
            for (int x = 0; x < 32; x += 2)
                *w++ = (px[y][x] & 0xF) << 4 | (px[y][x + 1] & 0xF);
    } else {
        for (int by = 0; by < 4; by++)
            for (int bx = 0; bx < 4; bx++)
                for (int row = 0; row < 8; row++)
                    for (int cp = 0; cp < 4; cp++)
                        *w++ = (px[by * 8 + row][bx * 8 + cp * 2] & 0xF) << 4 |
                               (px[by * 8 + row][bx * 8 + cp * 2 + 1] & 0xF);
        /* City Folk keeps the image four times over (0x800 bytes); PattView copies the first to the other three */
        for (int k = 1; k < 4; k++)
            memcpy(s->data + off + k * 0x200, s->data + off, 0x200);
    }
    s->modified = true;
    return true;
}

/* ====================================================================== letters */

static size_t letter_off(const ac_save_t *s, int p, int slot)
{
    return 0x56E0 + ac_player_offset(s, p) + (size_t)(slot < 0 || slot > 9 ? 0 : slot) * 0x390;
}

/* dMail_c::mPresent: 0x38E into a letter that starts at 0x56EA (letter_off() is 10 bytes earlier, which the other
 * offsets here allow for); +8 from letter_off() is the previous letter's present. */
int ac_get_letter_item(const ac_save_t *s, int p, int slot)
{
    return ac_u16(s, letter_off(s, p, slot) + 0x398);
}

void ac_get_letter_header(const ac_save_t *s, int p, int slot, char *out, size_t n)
{
    size_t off = letter_off(s, p, slot) + 0x18E;
    out[0] = 0;
    if (!ac_in_range(s, off, 64)) return;
    int first = 0; /* skip the stationery / type prefix: leading non-ASCII units */
    while (first < 32) {
        int c = s->data[off + first * 2] << 8 | s->data[off + first * 2 + 1];
        if (c == 0 || c <= 127) break;
        first++;
    }
    ac_read_utf16(s, off + first * 2, 64 - first * 2, out, n);
}
void ac_get_letter_body(const ac_save_t *s, int p, int slot, char *out, size_t n)
{
    ac_read_utf16(s, letter_off(s, p, slot) + 0x1D0, 0x390 - 0x1D0, out, n);
    char *a = out;
    while (*a && cp_space((uint8_t)*a))
        a++;
    memmove(out, a, strlen(a) + 1);
    trim_end(out);
    for (size_t i = strlen(out); i && (out[i - 1] == '\n' || out[i - 1] == '\r' || out[i - 1] == '\t'); i--)
        out[i - 1] = 0;
}
void ac_get_letter_sender(const ac_save_t *s, int p, int slot, char *out, size_t n)
{
    ac_read_utf16(s, letter_off(s, p, slot) + 0x0F0, 16, out, n);
}
bool ac_letter_empty(const ac_save_t *s, int p, int slot)
{
    size_t b = letter_off(s, p, slot);
    if (!ac_in_range(s, b, 0x390)) return true;
    for (int i = 0; i < 0x390; i++)
        if (s->data[b + i]) return false;
    return true;
}
int ac_letter_count(const ac_save_t *s, int p)
{
    int n = 0;
    for (int i = 0; i < 10; i++)
        n += !ac_letter_empty(s, p, i);
    return n;
}

/* ====================================================================== DLC */

static size_t dlc_off(int slot)
{
    return DLC_ITEMS_OFFSET + (size_t)slot * DLC_SLOT_SIZE;
}

bool ac_dlc_valid(const ac_save_t *s, int slot)
{
    if (ac_is_gc(s) || slot < 0 || slot >= DLC_SLOT_COUNT) return false;
    size_t off = dlc_off(slot);
    return ac_in_range(s, off, 0x12) && !memcmp(s->data + off, "BITM", 4) && ac_u16(s, off + 0x10) == DLC_VALID_MARKER;
}
int ac_dlc_count(const ac_save_t *s)
{
    int n = 0;
    for (int i = 0; i < DLC_SLOT_COUNT; i++)
        n += ac_dlc_valid(s, i);
    return n;
}
int ac_dlc_base_id(const ac_save_t *s, int slot)
{
    return ac_u16(s, dlc_off(slot) + 0x08);
}
int ac_dlc_item_code(const ac_save_t *s, int slot)
{
    return ac_dlc_base_id(s, slot) * 4 + 0x9000;
}
uint32_t ac_dlc_price(const ac_save_t *s, int slot)
{
    return ac_u32(s, dlc_off(slot) + 0x04);
}
void ac_set_dlc_price(ac_save_t *s, int slot, uint32_t v)
{
    ac_w32(s, dlc_off(slot) + 0x04, v);
}
void ac_dlc_name(const ac_save_t *s, int slot, int lang, char *out, size_t n)
{
    if (lang < 0 || lang >= 10) {
        if (n) out[0] = 0;
        return;
    }
    ac_read_utf16(s, dlc_off(slot) + 0x12 + lang * 0x22, 0x22, out, n);
}
void ac_set_dlc_name(ac_save_t *s, int slot, int lang, const char *name)
{
    if (lang < 0 || lang >= 10) return;
    ac_write_utf16(s, dlc_off(slot) + 0x12 + lang * 0x22, name, 16, 0x22);
}
int ac_dlc_class_index(const ac_save_t *s, int slot)
{
    return ac_u8(s, dlc_off(slot) + 0x166);
}
int ac_dlc_drop_model(const ac_save_t *s, int slot)
{
    return ac_u8(s, dlc_off(slot) + 0x168);
}

void ac_clear_dlc_slot(ac_save_t *s, int slot)
{
    size_t off = dlc_off(slot);
    if (slot < 0 || slot >= DLC_SLOT_COUNT || !ac_in_range(s, off, DLC_SLOT_SIZE)) return;
    memset(s->data + off, 0, DLC_SLOT_SIZE);
    s->modified = true;
}

bool ac_write_dlc_slot(ac_save_t *s, int slot, const uint8_t *bitm, size_t n)
{
    if (slot < 0 || slot >= DLC_SLOT_COUNT || n > DLC_SLOT_SIZE) return false;
    size_t off = dlc_off(slot);
    if (!ac_in_range(s, off, DLC_SLOT_SIZE)) return false;
    memset(s->data + off, 0, DLC_SLOT_SIZE);
    memcpy(s->data + off, bitm, n);
    ac_w32(s, off + DLC_SLOT_SIZE - 4, crc_stream(s, off, off + DLC_SLOT_SIZE - 4, CRC_SEED_DLC));
    return true;
}

int ac_dlc_slot_for_code(const ac_save_t *s, int code)
{
    for (int i = 0; i < DLC_SLOT_COUNT; i++)
        if (ac_dlc_valid(s, i) && ac_dlc_item_code(s, i) == (code & ~3)) return i;
    return -1;
}

/* EZ_DLC_Install's "put the DLC items into your pockets", but only into empty pocket slots and skipping items the
 * player already carries (it overwrote the first pockets) */
int ac_give_dlc_to_pockets(ac_save_t *s, int p)
{
    uint16_t pk[32];
    int n = ac_get_pockets(s, p, pk), added = 0;
    for (int slot = 0; slot < DLC_SLOT_COUNT; slot++) {
        if (!ac_dlc_valid(s, slot)) continue;
        int code = ac_dlc_item_code(s, slot), free_at = -1;
        bool have = false;
        for (int i = 0; i < n; i++) {
            if (pk[i] == code) have = true;
            if (free_at < 0 && pk[i] == s->prof.empty_item) free_at = i;
        }
        if (have) continue;
        if (free_at < 0) break;
        pk[free_at] = code, added++;
    }
    if (added) ac_set_pockets(s, p, pk, n);
    return added;
}

bool ac_import_dlc(ac_save_t *s, int slot, const uint8_t *raw, size_t n)
{
    if (n < 0x18C || memcmp(raw, "BITM", 4)) return false;
    return ac_write_dlc_slot(s, slot, raw, n);
}

int ac_find_empty_dlc_slot(const ac_save_t *s)
{
    for (int i = 0; i < DLC_SLOT_COUNT; i++)
        if (!ac_dlc_valid(s, i)) return i;
    return -1;
}

int ac_patch_catalog_for_dlc(ac_save_t *s, int p)
{
    size_t cat = CATALOG_BITMAP_OFF + ac_player_offset(s, p);
    if (!ac_in_range(s, cat, CATALOG_BITMAP_SIZE)) return 0;
    int n = 0;
    for (int slot = 0; slot < DLC_SLOT_COUNT; slot++) {
        if (!ac_dlc_valid(s, slot)) continue;
        int id = ac_dlc_base_id(s, slot);
        size_t bo = cat + (id >> 3);
        if (bo < cat + CATALOG_BITMAP_SIZE) {
            s->data[bo] |= 1 << (id & 7);
            n++;
        }
    }
    s->modified = true;
    return n;
}

bool ac_clone_dlc_slot(ac_save_t *s, int src, int dst)
{
    if (ac_is_gc(s) || src < 0 || src >= DLC_SLOT_COUNT || dst < 0 || dst >= DLC_SLOT_COUNT) return false;
    size_t soff = dlc_off(src);
    if (!ac_in_range(s, soff, DLC_SLOT_SIZE)) return false;
    uint8_t *tmp = malloc(DLC_SLOT_SIZE);
    if (!tmp) return false;
    memcpy(tmp, s->data + soff, DLC_SLOT_SIZE);
    bool ok = ac_write_dlc_slot(s, dst, tmp, DLC_SLOT_SIZE);
    free(tmp);
    return ok;
}

bool ac_create_dlc_entry(ac_save_t *s, int slot, const char *name, int base_id, uint32_t price, int class_idx,
                         int sub_id, int drop_model, int template_slot)
{
    if (slot < 0 || slot >= DLC_SLOT_COUNT || base_id < 0 || base_id > 0xFFFF) return false;
    uint8_t *buf = calloc(1, DLC_SLOT_SIZE);
    if (!buf) return false;
    if (template_slot >= 0 && template_slot < DLC_SLOT_COUNT && ac_dlc_valid(s, template_slot)) {
        size_t src = dlc_off(template_slot);
        memcpy(buf + 0x169, s->data + src + 0x169, 35);
        memcpy(buf + 0x18C, s->data + src + 0x18C, DLC_ASH0_SIZE);
    }
    memcpy(buf, "BITM", 4);
    buf[4] = price >> 24, buf[5] = price >> 16, buf[6] = price >> 8, buf[7] = price;
    buf[8] = base_id >> 8, buf[9] = base_id;
    buf[0x0A] = (sub_id >> 8) & 0xFF, buf[0x0B] = sub_id & 0xFF;
    buf[0x10] = DLC_VALID_MARKER >> 8, buf[0x11] = DLC_VALID_MARKER & 0xFF;
    buf[0x166] = class_idx, buf[0x167] = slot, buf[0x168] = drop_model;
    uint8_t enc[0x22];
    memset(enc, 0, sizeof(enc));
    const char *p = name;
    for (int i = 0; i < 16 && *p; i++) {
        int cp = utf8_get(&p);
        if (cp >= 0x10000) cp = '?';
        enc[i * 2] = cp >> 8, enc[i * 2 + 1] = cp;
    }
    for (int l = 0; l < 10; l++)
        memcpy(buf + 0x12 + l * 0x22, enc, 0x22);
    bool ok = ac_write_dlc_slot(s, slot, buf, DLC_SLOT_SIZE);
    free(buf);
    return ok;
}

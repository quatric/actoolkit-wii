#include "vff.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define ROOT_BYTES 4096
#define DIR_ENT    32

typedef struct {
    uint8_t *d;
    size_t len;
    uint32_t cs, cnt, tsz, base,
        maxc; /* cluster size, FAT entries, bytes of one FAT, data start, highest usable cluster */
    bool fat16;
    uint32_t eoc; /* the first end-of-chain value */
} vol_t;

static uint32_t be16(const uint8_t *p)
{
    return p[0] << 8 | p[1];
}
static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}
static uint32_t le16(const uint8_t *p)
{
    return p[0] | p[1] << 8;
}
static uint32_t le32(const uint8_t *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}
static void put_le16(uint8_t *p, uint32_t v)
{
    p[0] = v;
    p[1] = v >> 8;
}
static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = v;
    p[1] = v >> 8;
    p[2] = v >> 16;
    p[3] = v >> 24;
}

static bool open_vol(vol_t *v, uint8_t *d, size_t len)
{
    if (len < 0x1000 || memcmp(d, "VFF ", 4)) return false;
    uint32_t endian = be16(d + 4), cs = be16(d + 12);
    if (endian == 0xFEFF)
        cs *= 16;
    else if (endian == 0xFFFE) { /* made by the SDK's PC tools: the field is bit-reversed, in units of 128 */
        uint32_t r = 0;
        for (int i = 0; i < 16; i++)
            r |= ((cs >> i) & 1u) << (15 - i);
        cs = r * 128;
    } else
        return false;
    uint32_t vol = be32(d + 8);
    if (!cs || cs > 0x10000 || vol > len) return false;
    v->d = d, v->len = len, v->cs = cs, v->cnt = vol / cs;
    if (v->cnt < 2 || v->cnt > 0xFFF5) return false;
    v->fat16 = v->cnt > 0xFF5;
    uint32_t fs = v->fat16 ? v->cnt * 2 : ((v->cnt + 1) / 2) * 3;
    v->tsz = (fs + cs - 1) / cs * cs;
    v->base = 32 + v->tsz * 2;
    if (v->base + ROOT_BYTES > len) return false;
    v->maxc = (uint32_t)((len - v->base - ROOT_BYTES) / cs) + 1; /* cluster n starts at base + 4096 + cs * (n - 2) */
    if (v->maxc > v->cnt - 1) v->maxc = v->cnt - 1;
    v->eoc = v->fat16 ? 0xFFF8 : 0xFF8;
    return true;
}

static uint32_t fat_get(const vol_t *v, uint32_t i)
{
    const uint8_t *t = v->d + 32;
    if (v->fat16) return le16(t + i * 2);
    const uint8_t *p = t + (i / 2) * 3;
    return i & 1 ? (p[1] >> 4) | (p[2] << 4) : p[0] | ((p[1] & 0xF) << 8);
}

static void fat_set(vol_t *v, uint32_t i, uint32_t val)
{
    for (int copy = 0; copy < 2; copy++) { /* the backup table too */
        uint8_t *t = v->d + 32 + (size_t)copy * v->tsz;
        if (v->fat16) {
            put_le16(t + i * 2, val);
            continue;
        }
        uint8_t *p = t + (i / 2) * 3;
        if (i & 1) {
            p[1] = (p[1] & 0x0F) | ((val & 0xF) << 4);
            p[2] = val >> 4;
        } else {
            p[0] = val;
            p[1] = (p[1] & 0xF0) | ((val >> 8) & 0xF);
        }
    }
}

static uint8_t *cluster(const vol_t *v, uint32_t n)
{
    return v->d + v->base + ROOT_BYTES + (size_t)v->cs * (n - 2);
}

static uint8_t lfn_checksum(const uint8_t sfn[11])
{
    uint8_t s = 0;
    for (int i = 0; i < 11; i++)
        s = ((s & 1) << 7) + (s >> 1) + sfn[i];
    return s;
}

/* The directory entry for `name` (long name, or the 8.3 name), as its offset in the root; -1 if none. *first gets
 * the offset of its first long-name entry. */
static int find_entry(const vol_t *v, const char *name, int *first)
{
    const uint8_t *root = v->d + v->base;
    int lfn_at = -1;
    char lname[260];
    size_t ln = 0;
    for (int o = 0; o < ROOT_BYTES; o += DIR_ENT) {
        const uint8_t *e = root + o;
        if (e[0] == 0) break;
        if (e[0] == 0xE5) {
            lfn_at = -1;
            continue;
        }
        if ((e[11] & 0x0F) == 0x0F) {
            if (e[0] & 0x40) {
                lfn_at = o;
                ln = 0;
                memset(lname, 0, sizeof lname);
            }
            int seq = (e[0] & 0x3F) - 1;
            static const uint8_t pos[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
            for (int k = 0; k < 13; k++) {
                uint32_t c = le16(e + pos[k]);
                size_t at = (size_t)seq * 13 + k;
                if (c == 0 || c == 0xFFFF || at >= sizeof lname - 1) break;
                lname[at] = c < 0x80 ? (char)c : '?';
                if (at + 1 > ln) ln = at + 1;
            }
            continue;
        }
        char sn[16];
        int p = 0;
        for (int i = 0; i < 8 && e[i] != ' '; i++)
            sn[p++] = e[i];
        if (e[8] != ' ') {
            sn[p++] = '.';
            for (int i = 8; i < 11 && e[i] != ' '; i++)
                sn[p++] = e[i];
        }
        sn[p] = 0;
        bool hit = !strcasecmp(sn, name) || (lfn_at >= 0 && ln && !strcasecmp(lname, name));
        if (hit && !(e[11] & 0x08)) {
            *first = lfn_at >= 0 ? lfn_at : o;
            return o;
        }
        lfn_at = -1;
    }
    return -1;
}

static void free_chain(vol_t *v, uint32_t c)
{
    for (uint32_t guard = 0; c >= 2 && c <= v->maxc && guard < v->cnt; guard++) {
        uint32_t nx = fat_get(v, c);
        fat_set(v, c, 0);
        c = nx;
    }
}

uint8_t *vff_get(const uint8_t *vff, size_t len, const char *name, size_t *n)
{
    vol_t v;
    if (!open_vol(&v, (uint8_t *)vff, len)) return NULL;
    int first, o = find_entry(&v, name, &first);
    if (o < 0) return NULL;
    const uint8_t *e = v.d + v.base + o;
    uint32_t c = le16(e + 26), size = le32(e + 28);
    if (size > len) return NULL;
    uint8_t *out = malloc(size ? size : 1);
    if (!out) return NULL;
    size_t got = 0;
    for (uint32_t guard = 0; got < size && c >= 2 && c <= v.maxc && guard < v.cnt; guard++) {
        size_t take = size - got < v.cs ? size - got : v.cs;
        memcpy(out + got, cluster(&v, c), take);
        got += take;
        c = fat_get(&v, c);
    }
    if (got != size) {
        free(out);
        return NULL;
    }
    *n = size;
    return out;
}

bool vff_put(uint8_t *vff, size_t len, const char *name, const uint8_t *data, size_t n, const char **err)
{
    vol_t v;
    if (!open_vol(&v, vff, len)) {
        *err = "That isn't a VFF volume.";
        return false;
    }
    size_t nl = strlen(name);
    if (!nl || nl > 255) {
        *err = "Bad file name.";
        return false;
    }

    /* the old copy goes first, so its clusters count as free */
    int first, old = find_entry(&v, name, &first);
    uint32_t oldc = 0;
    if (old >= 0) oldc = le16(v.d + v.base + old + 26);

    uint32_t need = n ? (uint32_t)((n + v.cs - 1) / v.cs) : 0, have = 0;
    for (uint32_t c = 2; c <= v.maxc; c++)
        if (!fat_get(&v, c)) have++;
    if (oldc)
        for (uint32_t c = oldc, g = 0; c >= 2 && c <= v.maxc && g < v.cnt; g++, c = fat_get(&v, c))
            have++;
    if (need > have) {
        *err = "The VFF has no room for the download.";
        return false;
    }

    /* the directory slots: a long-name entry per 13 characters, plus the short one */
    uint32_t lfns = (uint32_t)((nl + 12) / 13), slots = lfns + 1;
    uint8_t *root = v.d + v.base;
    int at = -1;
    for (int o = 0, run = 0; o < ROOT_BYTES; o += DIR_ENT) {
        bool is_free = (root[o] == 0 || root[o] == 0xE5) || (old >= 0 && o >= first && o <= old);
        if (!is_free) {
            run = 0;
            at = -1;
            continue;
        } /* a too-short gap must not stay a candidate */
        if (!run++) at = o;
        if (run == (int)slots) break;
        if (o + DIR_ENT >= ROOT_BYTES) at = -1; /* ran out of directory before the run was long enough */
    }
    if (at < 0) {
        *err = "The VFF's root directory is full.";
        return false;
    }
    if (old >= 0) { /* mark the old entries deleted */
        for (int o = first; o <= old; o += DIR_ENT)
            root[o] = 0xE5;
        free_chain(&v, oldc);
    }

    /* the short name: BASE~N.EXT, upper case, unused */
    uint8_t sfn[11];
    const char *dot = strrchr(name, '.');
    size_t bl = dot ? (size_t)(dot - name) : nl;
    for (int tryn = 1; tryn < 100; tryn++) {
        memset(sfn, ' ', 11);
        char tail[8];
        int tl = snprintf(tail, sizeof tail, "~%d", tryn), p = 0;
        for (size_t i = 0; i < bl && p < 8 - tl; i++) {
            char ch = name[i];
            if (ch == ' ' || ch == '.') continue;
            sfn[p++] = (uint8_t)(isalnum((unsigned char)ch) || ch == '_' ? toupper((unsigned char)ch) : '_');
        }
        memcpy(sfn + p, tail, tl);
        if (dot)
            for (int i = 0, q = 8; dot[1 + i] && q < 11; i++)
                sfn[q++] = (uint8_t)toupper((unsigned char)dot[1 + i]);
        bool taken = false;
        for (int o = 0; o < ROOT_BYTES && root[o]; o += DIR_ENT)
            if (root[o] != 0xE5 && (root[o + 11] & 0x0F) != 0x0F && !memcmp(root + o, sfn, 11)) taken = true;
        if (!taken) break;
    }

    /* data clusters, first fit */
    uint32_t head = 0, prev = 0;
    for (uint32_t c = 2, got = 0; got < need && c <= v.maxc; c++) {
        if (fat_get(&v, c)) continue;
        if (prev)
            fat_set(&v, prev, c);
        else
            head = c;
        prev = c;
        got++;
        size_t off = (size_t)(got - 1) * v.cs, take = n - off < v.cs ? n - off : v.cs;
        memset(cluster(&v, c), 0, v.cs);
        memcpy(cluster(&v, c), data + off, take);
    }
    if (prev) fat_set(&v, prev, v.fat16 ? 0xFFFF : 0xFFF);

    /* long-name entries (last piece first), then the short entry */
    uint8_t sum = lfn_checksum(sfn);
    static const uint8_t pos[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
    for (uint32_t k = 0; k < lfns; k++) {
        uint32_t seq = lfns - k; /* entry k holds piece seq */
        uint8_t *e = root + at + k * DIR_ENT;
        memset(e, 0xFF, DIR_ENT);
        e[0] = seq | (seq == lfns ? 0x40 : 0);
        e[11] = 0x0F, e[12] = 0, e[13] = sum;
        put_le16(e + 26, 0);
        for (int j = 0; j < 13; j++) {
            size_t ci = (size_t)(seq - 1) * 13 + j;
            uint32_t ch = ci < nl ? (uint8_t)name[ci] : ci == nl ? 0 : 0xFFFF;
            put_le16(e + pos[j], ch);
        }
    }
    uint8_t *e = root + at + lfns * DIR_ENT;
    memset(e, 0, DIR_ENT);
    memcpy(e, sfn, 11);
    e[11] = 0x20;
    time_t t = time(NULL);
    struct tm tmv, *tp = gmtime_r(&t, &tmv);
    uint32_t date = 0x21, tm = 0; /* 1980-01-01 when the clock is unusable */
    if (tp && tp->tm_year >= 80) {
        date = ((uint32_t)(tp->tm_year - 80) << 9) | ((uint32_t)(tp->tm_mon + 1) << 5) | (uint32_t)tp->tm_mday;
        tm = ((uint32_t)tp->tm_hour << 11) | ((uint32_t)tp->tm_min << 5) | (uint32_t)(tp->tm_sec / 2);
    }
    put_le16(e + 14, tm), put_le16(e + 16, date), put_le16(e + 18, date), put_le16(e + 22, tm), put_le16(e + 24, date);
    put_le16(e + 26, head);
    put_le32(e + 28, (uint32_t)n);
    return true;
}

/* GameCube memory cards: adapted from GodModeWii's mcard.c (GPL-3.0). */
#include "mcard.h"

#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define GCI_HEADER     0x40u
#define CHUNK          (32u * 1024)
#define CARD_READ_SIZE 0x200u

static u8 *work[2];
static bool inited, mounted[2];
static u8 *bounce;

static void put16(u8 *p, u32 v)
{
    p[0] = v >> 8;
    p[1] = v;
}
static void put32(u8 *p, u32 v)
{
    put16(p, v >> 16);
    put16(p + 2, v);
}

/* libogc2 has no raw directory entry access: the 0x40 byte .gci header is rebuilt from card_stat */
static s32 gci_header(s32 chn, const card_dir *dir, u8 *h)
{
    card_stat st;
    s32 r = CARD_GetStatus(chn, dir->fileno, &st);
    if (r != CARD_ERROR_READY) return r;
    memset(h, 0xFF, GCI_HEADER);
    memcpy(h, st.gamecode, 4);
    memcpy(h + 4, st.company, 2);
    h[7] = st.banner_fmt;
    memcpy(h + 8, st.filename, CARD_FILENAMELEN);
    put32(h + 0x28, st.time);
    put32(h + 0x2C, st.icon_addr);
    put16(h + 0x30, st.icon_fmt);
    put16(h + 0x32, st.icon_speed);
    h[0x34] = dir->permissions;
    h[0x35] = 0;
    put16(h + 0x36, 0);
    put16(h + 0x38, st.len / 0x2000);
    put32(h + 0x3C, st.comment_addr);
    return CARD_ERROR_READY;
}

static void clean(char *s)
{
    for (; *s; s++)
        if (!((*s >= '0' && *s <= '9') || (*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') || *s == ' ' ||
              *s == '.' || *s == '_' || *s == '-'))
            *s = '_';
}

static bool is_ac(const char *g)
{
    return !memcmp(g, "GAFE", 4) || !memcmp(g, "GAFP", 4) || !memcmp(g, "GAFU", 4) || !memcmp(g, "GAEJ", 4) ||
           !memcmp(g, "GAEE", 4);
}

int mc_scan(int chn, mc_save_t *out, int max, char *note, size_t nn)
{
    s32 mem = 0, sect = 0;
    if (!inited) {
        CARD_Init(NULL, NULL);
        inited = true;
    }
    if (mounted[chn]) CARD_Unmount(chn), mounted[chn] = false;
    s32 r = CARD_ProbeEx(chn, &mem, &sect);
    if (r == CARD_ERROR_NOCARD) {
        snprintf(note, nn, "no card");
        return -1;
    }
    if (r == CARD_ERROR_WRONGDEVICE) {
        snprintf(note, nn, "not a memory card");
        return -1;
    }
    if (r < 0) {
        snprintf(note, nn, "card not readable (%d)", (int)r);
        return -1;
    }
    if (!work[chn]) work[chn] = memalign(32, CARD_WORKAREA);
    if (!work[chn]) {
        snprintf(note, nn, "out of memory");
        return -1;
    }
    r = CARD_ERROR_BUSY;
    for (int t = 0; t < 20 && (r == CARD_ERROR_BUSY || r == CARD_ERROR_IOERROR); t++) {
        r = CARD_Mount(chn, work[chn], NULL);
        if (r == CARD_ERROR_BUSY || r == CARD_ERROR_IOERROR) usleep(100 * 1000);
    }
    if (r < 0 && r != CARD_ERROR_ENCODING) {
        snprintf(note, nn, "mount failed (%d)", (int)r);
        return -1;
    }
    mounted[chn] = true;

    int n = 0;
    card_dir dir;
    r = CARD_FindFirst(chn, &dir, true);
    while (r == CARD_ERROR_READY && n < max) {
        char co[3], gc[5], fn[CARD_FILENAMELEN + 1];
        memcpy(gc, dir.gamecode, 4), gc[4] = 0;
        if (is_ac((const char *)dir.gamecode)) {
            memcpy(co, dir.company, 2), co[2] = 0;
            memcpy(fn, dir.filename, CARD_FILENAMELEN), fn[CARD_FILENAMELEN] = 0;
            clean(co), clean(gc), clean(fn);
            mc_save_t *v = &out[n++];
            memcpy(v->game, dir.gamecode, 4), v->game[4] = 0;
            v->len = dir.filelen;
            v->dir = dir;
            snprintf(v->name, sizeof v->name, "%s-%s-%s", co, gc, fn);
        }
        r = CARD_FindNext(&dir);
    }
    snprintf(note, nn, "%d Animal Crossing save%s", n, n == 1 ? "" : "s");
    return n;
}

u8 *mc_read_gci(int chn, const mc_save_t *sv, size_t *len)
{
    u8 *img = malloc(GCI_HEADER + sv->len);
    if (!img) return NULL;
    if (gci_header(chn, &sv->dir, img) != CARD_ERROR_READY) {
        free(img);
        return NULL;
    }
    if (!bounce && !(bounce = memalign(32, CHUNK))) {
        free(img);
        return NULL;
    }
    card_file cf;
    if (CARD_OpenEntry(chn, (card_dir *)&sv->dir, &cf) != CARD_ERROR_READY) {
        free(img);
        return NULL;
    }
    s32 r = CARD_ERROR_READY;
    for (u32 off = 0; off < sv->len && r == CARD_ERROR_READY; off += CHUNK) {
        u32 n = sv->len - off > CHUNK ? CHUNK : sv->len - off;
        n = (n + CARD_READ_SIZE - 1) & ~(CARD_READ_SIZE - 1);
        r = CARD_Read(&cf, bounce, n, off);
        if (r == CARD_ERROR_READY) memcpy(img + GCI_HEADER + off, bounce, sv->len - off > n ? n : sv->len - off);
    }
    CARD_Close(&cf);
    if (r != CARD_ERROR_READY) {
        free(img);
        return NULL;
    }
    *len = GCI_HEADER + sv->len;
    return img;
}

bool mc_write_gci(int chn, const mc_save_t *sv, const u8 *gci, size_t len, const char **err)
{
    if (len != GCI_HEADER + sv->len) {
        *err = "The save changed size";
        return false;
    }
    if (!bounce && !(bounce = memalign(32, CHUNK))) {
        *err = "Out of memory";
        return false;
    }
    card_file cf;
    s32 r = CARD_OpenEntry(chn, (card_dir *)&sv->dir, &cf);
    if (r != CARD_ERROR_READY) {
        *err = "Can't open the save on the card";
        return false;
    }
    for (u32 off = 0; off < sv->len && r == CARD_ERROR_READY; off += CHUNK) {
        u32 n = sv->len - off > CHUNK ? CHUNK : sv->len - off;
        memcpy(bounce, gci + GCI_HEADER + off, n);
        r = CARD_Write(&cf, bounce, n, off);
    }
    CARD_Close(&cf);
    if (r != CARD_ERROR_READY) {
        *err = r == CARD_ERROR_NOCARD   ? "Memory card removed"
               : r == CARD_ERROR_NOPERM ? "The card refused the write"
                                        : "Memory card write failed";
        return false;
    }
    return true;
}

void mc_shutdown(void)
{
    for (int c = 0; c < 2; c++)
        if (mounted[c]) CARD_Unmount(c), mounted[c] = false;
}

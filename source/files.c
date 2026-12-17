/* Files: see files.h. The data.bin layout and keys are from GodModeWii's databin.c (GPL-3.0). */
#include "files.h"

#include <dirent.h>
#include <fat.h>
#include <malloc.h>
#include <ogc/isfs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <ogc/ios.h>
#include <ogc/ipc.h>

#include "aes.h"
#include "ui.h"
#include "ahbprot.h"
#include "iospatch.h"

static const char *const ROOTS[] = {"sd:/", "usb:/", "fat:/", "usb1:/", "usb2:/"};
#define NROOTS (int)(sizeof ROOTS / sizeof ROOTS[0])
static bool nand_ok;
bool nand_full; /* the ISFS permission check was patched, so other titles' saves open */

static bool is_dolphin(void)
{
    s32 fd = IOS_Open("/dev/dolphin", IPC_OPEN_NONE);
    if (fd >= 0) {
        IOS_Close(fd);
        return true;
    }
    return false;
}

void files_init(void)
{
    fatInitDefault();

    /* Cross-title NAND access (the City Folk save lives under another title). A stock IOS refuses
     * ISFS_Open on /title/00010000/... with -102 regardless of AHBPROT, so the permission check in
     * the running IOS is patched in place. That needs HW_AHBPROT off: the Homebrew Channel leaves it
     * off for an app whose meta.xml carries <ahb_access/>; if some other loader didn't, turn it off
     * through /dev/sha first. Dolphin emulates ISFS and needs none of this (and has no IOS to patch). */
    if (!is_dolphin()) {
        if (!AHBPROT_DISABLED) ahbprot_disable();
        if (AHBPROT_DISABLED) nand_full = iospatch_isfs() > 0;
    } else {
        nand_full = true;
    }

    nand_ok = ISFS_Initialize() >= 0;
}

static bool root_ok(const char *r)
{
    DIR *d = opendir(r);
    if (!d) return false;
    closedir(d);
    return true;
}

bool sd_dir(char *out, size_t n)
{
    for (int i = 0; i < NROOTS; i++) {
        if (!root_ok(ROOTS[i])) continue;
        snprintf(out, n, "%sACToolkit", ROOTS[i]);
        mkdir(out, 0777);
        return true;
    }
    return false;
}

uint8_t *read_whole(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = n > 0 && n <= 16 * 1024 * 1024 ? malloc(n) : NULL;
    if (b && fread(b, 1, n, f) != (size_t)n) {
        free(b);
        b = NULL;
    }
    fclose(f);
    if (b) *len = n;
    return b;
}

bool write_whole(const char *path, const uint8_t *buf, size_t len)
{
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    bool ok = fwrite(buf, 1, len, f) == len;
    return fclose(f) == 0 && ok;
}

/* ---------------------------------------------------------------- browser */

typedef struct {
    char name[256];
    bool dir;
    long size;
} ent_t;
typedef struct {
    ent_t *e;
    int n;
} dirlist_t;

static int cmp_ent(const void *a, const void *b)
{
    const ent_t *x = a, *y = b;
    if (x->dir != y->dir) return x->dir ? -1 : 1;
    return strcasecmp(x->name, y->name);
}

static void ent_row(int i, char *out, size_t n, void *ctx)
{
    dirlist_t *l = ctx;
    if (l->e[i].dir)
        snprintf(out, n, "[%s]", l->e[i].name);
    else
        snprintf(out, n, "%-40.40s %9ld", l->e[i].name, l->e[i].size);
}

static bool read_dir(const char *path, dirlist_t *l)
{
    DIR *d = opendir(path);
    if (!d) return false;
    int cap = 64;
    l->e = malloc(cap * sizeof(ent_t));
    l->n = 0;
    struct dirent *de;
    while (l->e && (de = readdir(d))) {
        if (!strcmp(de->d_name, ".")) continue;
        if (l->n == cap) {
            ent_t *g = realloc(l->e, (cap *= 2) * sizeof(ent_t));
            if (!g) break;
            l->e = g;
        }
        ent_t *e = &l->e[l->n];
        snprintf(e->name, sizeof e->name, "%s", de->d_name);
        char full[600];
        struct stat st;
        snprintf(full, sizeof full, "%s%s", path, de->d_name);
        e->dir = de->d_type == DT_DIR || (stat(full, &st) == 0 && S_ISDIR(st.st_mode));
        e->size = !e->dir && stat(full, &st) == 0 ? (long)st.st_size : 0;
        if (!strcmp(e->name, "..")) continue; /* the browser has its own way up */
        l->n++;
    }
    closedir(d);
    if (l->e) qsort(l->e, l->n, sizeof(ent_t), cmp_ent);
    return l->e != NULL;
}

bool browse_file_at(const char *title, const char *start, char *out, size_t n)
{
    char path[600] = "";
    int rootsel[NROOTS], nr = 0;
    for (int i = 0; i < NROOTS; i++)
        if (root_ok(ROOTS[i])) rootsel[nr++] = i;
    if (!nr) {
        ui_message("No drive", "No SD card or USB drive was found (FAT formatted).");
        return false;
    }
    bool at_roots = nr > 1;
    if (!at_roots) snprintf(path, sizeof path, "%s", ROOTS[rootsel[0]]);
    if (start && start[0]) {
        snprintf(path, sizeof path, "%s", start);
        at_roots = false;
    }
    for (;;) {
        if (at_roots) {
            const char *names[NROOTS];
            for (int i = 0; i < nr; i++)
                names[i] = ROOTS[rootsel[i]];
            int r = ui_menu(title, names, nr, 0);
            if (r < 0) return false;
            snprintf(path, sizeof path, "%s", names[r]);
            at_roots = false;
            continue;
        }
        dirlist_t l = {0};
        if (!read_dir(path, &l)) {
            ui_message("Can't read this folder", path);
            free(l.e);
            return false;
        }
        char t[200];
        snprintf(t, sizeof t, "%s  %s", title, path);
        int r = ui_list(t, l.n, ent_row, &l, 0, "A: Open  B: Up", 0, NULL);
        if (r < 0) {
            free(l.e);
            /* up one level, or back to the drive list */
            size_t len = strlen(path);
            if (len && path[len - 1] == '/') path[--len] = 0;
            char *slash = strrchr(path, '/');
            if (slash) {
                slash[1] = 0;
                continue;
            } /* "sd:/dir" goes to "sd:/"; "sd:" (was the drive) has none */
            if (nr > 1) {
                at_roots = true;
                continue;
            }
            return false;
        }
        if (l.e[r].dir) {
            size_t len = strlen(path);
            snprintf(path + len, sizeof path - len, "%s/", l.e[r].name);
            free(l.e);
            continue;
        }
        snprintf(out, n, "%s%s", path, l.e[r].name);
        free(l.e);
        return true;
    }
}

bool browse_file(const char *title, char *out, size_t n)
{
    return browse_file_at(title, NULL, out, n);
}

/* ---------------------------------------------------------------- NAND */

/* City Folk's save: /title/00010000/525555xx/data/rvforest.dat (xx = the region: E, P, J, K ...). The four known
 * regions are tried directly, then every 525555xx title found on the NAND; the file name is tried in lower case, then
 * upper case. nand_diag says what failed when nothing opens. */
char nand_diag[240];

static bool nand_try(const char *p, char paths[4][64], int *n)
{
    for (int i = 0; i < *n; i++)
        if (!strcmp(paths[i], p)) return true;
    s32 fd = ISFS_Open(p, ISFS_OPEN_READ);
    if (fd < 0) {
        size_t l = strlen(nand_diag);
        snprintf(nand_diag + l, sizeof nand_diag - l, "%s: error %d\n", p + 16, (int)fd); /* from the title id on */
        return false;
    }
    ISFS_Close(fd);
    snprintf(paths[(*n)++], 64, "%s", p);
    return true;
}

static void nand_try_title(const char *id, char paths[4][64], int *n)
{
    static const char *const NAMES[2] = {"rvforest.dat", "RVFOREST.DAT"};
    for (int k = 0; k < 2 && *n < 4; k++) {
        char p[64];
        snprintf(p, sizeof p, "/title/00010000/%s/data/%s", id, NAMES[k]);
        if (nand_try(p, paths, n)) break;
    }
}

int nand_find_accf(char paths[4][64])
{
    static const char *const IDS[4] = {"52555545", "52555550", "5255554a", "5255554b"}; /* RUUE RUUP RUUJ RUUK */
    int n = 0;
    nand_diag[0] = 0;
    if (!nand_ok) {
        snprintf(nand_diag, sizeof nand_diag, "The NAND filesystem could not be started.");
        return 0;
    }
    for (int i = 0; i < 4; i++)
        nand_try_title(IDS[i], paths, &n);
    u32 cnt = 0;
    s32 r = ISFS_ReadDir("/title/00010000", NULL, &cnt);
    if (r < 0 || !cnt) {
        size_t l = strlen(nand_diag);
        snprintf(nand_diag + l, sizeof nand_diag - l, "Listing /title/00010000: error %d\n", (int)r);
        return n;
    }
    char *list = memalign(32, cnt * 13 + 32);
    if (!list) return n;
    memset(list, 0, cnt * 13 + 32);
    if (ISFS_ReadDir("/title/00010000", list, &cnt) >= 0)
        for (u32 i = 0; i < cnt && n < 4; i++) {
            const char *id = list + i * 13;
            if (!strncasecmp(id, "525555", 6) && strlen(id) == 8) nand_try_title(id, paths, &n);
        }
    free(list);
    return n;
}

uint8_t *nand_read(const char *path, size_t *len, int *err)
{
    *err = 0;
    s32 fd = ISFS_Open(path, ISFS_OPEN_READ);
    if (fd < 0) {
        *err = fd;
        return NULL;
    }
    fstats *st = memalign(32, sizeof(fstats));
    if (!st || ISFS_GetFileStats(fd, st) < 0) {
        free(st);
        ISFS_Close(fd);
        *err = -1;
        return NULL;
    }
    u32 size = st->file_length;
    free(st);
    uint8_t *buf = malloc(size ? size : 1), *chunk = memalign(32, 0x8000);
    if (!buf || !chunk) {
        free(buf);
        free(chunk);
        ISFS_Close(fd);
        *err = -2;
        return NULL;
    }
    u32 done = 0;
    while (done < size) {
        u32 n = size - done > 0x8000 ? 0x8000 : size - done;
        s32 r = ISFS_Read(fd, chunk, n);
        if (r <= 0) {
            *err = r;
            free(buf);
            free(chunk);
            ISFS_Close(fd);
            return NULL;
        }
        memcpy(buf + done, chunk, r);
        done += r;
    }
    free(chunk);
    ISFS_Close(fd);
    *len = size;
    return buf;
}

bool nand_write(const char *path, const uint8_t *buf, size_t len, int *err)
{
    *err = 0;
    s32 fd = ISFS_Open(path, ISFS_OPEN_RW);
    if (fd < 0) {
        *err = fd;
        return false;
    }
    uint8_t *chunk = memalign(32, 0x8000);
    if (!chunk) {
        ISFS_Close(fd);
        *err = -2;
        return false;
    }
    size_t done = 0;
    bool ok = true;
    while (done < len) {
        u32 n = len - done > 0x8000 ? 0x8000 : len - done;
        memcpy(chunk, buf + done, n);
        s32 r = ISFS_Write(fd, chunk, n);
        if (r != (s32)n) {
            *err = r;
            ok = false;
            break;
        }
        done += n;
    }
    free(chunk);
    ISFS_Close(fd);
    return ok;
}

/* ---------------------------------------------------------------- data.bin */

#define HDR_SIZE   0xF0C0u
#define BK_SIZE    0x80u
#define FHDR_SIZE  0x80u
#define FILE_MAGIC 0x03ADF17Eu
#define MAX_FILES  2048

static const uint8_t SD_KEY[16] = {0xAB, 0x01, 0xB9, 0xD8, 0xE1, 0x62, 0x2B, 0x08,
                                   0xAF, 0xBA, 0xD8, 0x4D, 0xBF, 0xC2, 0xA5, 0x5D};
static const uint8_t SD_IV[16] = {0x21, 0x67, 0x12, 0xE6, 0xAA, 0x1F, 0x68, 0x9F,
                                  0x95, 0xC5, 0xA2, 0x23, 0x24, 0xDC, 0x6A, 0x98};

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

bool databin_is(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint8_t *h = memalign(32, HDR_SIZE + BK_SIZE);
    bool ok = false;
    if (h && fread(h, 1, HDR_SIZE + BK_SIZE, f) == HDR_SIZE + BK_SIZE) {
        aes128_t c;
        aes128_init_dec(&c, SD_KEY);
        aes128_cbc_decrypt(&c, SD_IV, h, h, HDR_SIZE);
        ok = be32(h + 8) >= 0x72A0 && be32(h + 8) <= 0xF0A0 && be32(h + HDR_SIZE) == 0x70 &&
             be32(h + HDR_SIZE + 4) == 0x426B0001;
    }
    free(h);
    fclose(f);
    return ok;
}

/* The ACCF save in a data.bin: RVFOREST.DAT, else a file of the save's size. The file headers (0x80 bytes) are in
 * the clear; each file's data is AES-CBC encrypted with the SD key and its own IV, padded to 64 bytes. */
uint8_t *databin_extract(const char *path, size_t *len, char *err, size_t errn)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(err, errn, "Can't open the file");
        return NULL;
    }
    uint8_t *hdr = memalign(32, HDR_SIZE), *out = NULL;
    uint8_t fh[FHDR_SIZE] __attribute__((aligned(32)));
    if (!hdr || fread(hdr, 1, HDR_SIZE, f) != HDR_SIZE) {
        snprintf(err, errn, "Not a data.bin");
        goto done;
    }
    aes128_t c;
    aes128_init_dec(&c, SD_KEY);
    aes128_cbc_decrypt(&c, SD_IV, hdr, hdr, HDR_SIZE);
    uint32_t bs = be32(hdr + 8);
    if (bs < 0x72A0 || bs > 0xF0A0) {
        snprintf(err, errn, "Not a data.bin");
        goto done;
    }
    uint8_t bk[BK_SIZE];
    if (fread(bk, 1, BK_SIZE, f) != BK_SIZE || be32(bk) != 0x70 || be32(bk + 4) != 0x426B0001) {
        snprintf(err, errn, "The data.bin's file list is damaged");
        goto done;
    }
    uint32_t nfiles = be32(bk + 0x0C);
    if (nfiles > MAX_FILES) {
        snprintf(err, errn, "The data.bin's file list is damaged");
        goto done;
    }
    long pos = HDR_SIZE + BK_SIZE;
    long best_pos = -1;
    uint32_t best_size = 0;
    uint8_t best_iv[16];
    for (uint32_t i = 0; i < nfiles; i++) {
        if (fseek(f, pos, SEEK_SET) || fread(fh, 1, FHDR_SIZE, f) != FHDR_SIZE || be32(fh) != FILE_MAGIC) {
            snprintf(err, errn, "The data.bin's file list is damaged");
            goto done;
        }
        pos += FHDR_SIZE;
        if (fh[10] == 2) continue; /* folder */
        uint32_t size = be32(fh + 4);
        char name[0x41];
        memcpy(name, fh + 11, 0x40);
        name[0x40] = 0;
        bool named = !strcasecmp(name, "RVFOREST.DAT");
        if (named || (best_pos < 0 && size == ACCF_SAVE_SIZE)) {
            best_pos = pos, best_size = size;
            memcpy(best_iv, fh + 0x50, 16);
            if (named) break;
        }
        uint64_t step = ((uint64_t)size + 63u) & ~63ull;
        if (step > (uint64_t)(0x7FFFFFFFL - pos)) break;
        pos += (long)step;
    }
    if (best_pos < 0 || best_size > 0x7FFFFFF0u) {
        snprintf(err, errn, "No Animal Crossing save in this data.bin");
        goto done;
    }
    uint32_t padded = (best_size + 15) & ~15u;
    out = malloc(padded);
    if (!out || fseek(f, best_pos, SEEK_SET) || fread(out, 1, padded, f) != padded) {
        snprintf(err, errn, "Can't read the save from the data.bin");
        free(out);
        out = NULL;
        goto done;
    }
    aes128_cbc_decrypt(&c, best_iv, out, out, padded);
    *len = best_size;
done:
    free(hdr);
    fclose(f);
    return out;
}

/* ---------------------------------------------------------------- opening */

bool load_any(ac_save_t *s, const char *path, char *err, size_t errn)
{
    size_t len = 0;
    uint8_t *buf = NULL;
    const char *keep = path;
    if (!strncmp(path, NAND_PREFIX, strlen(NAND_PREFIX))) {
        int e;
        buf = nand_read(path + strlen(NAND_PREFIX), &len, &e);
        if (!buf) {
            snprintf(err, errn, "Can't read the NAND save (error %d)", e);
            return false;
        }
    } else if (databin_is(path)) {
        buf = databin_extract(path, &len, err, errn);
        if (!buf) return false;
        keep = ""; /* a data.bin can't be written back: its signature is the console's */
    } else {
        buf = read_whole(path, &len);
        if (!buf) {
            snprintf(err, errn, "Can't read the file");
            return false;
        }
    }
    if (!ac_load(s, buf, len, keep)) {
        free(buf);
        snprintf(err, errn, "Not an Animal Crossing save (size 0x%X)", (unsigned)len);
        return false;
    }
    return true;
}

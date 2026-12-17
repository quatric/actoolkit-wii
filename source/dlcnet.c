#include "dlcnet.h"

#include <errno.h>
#include <network.h>
#include <ogc/lwp_watchdog.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wiiupdate.h>

#include "aes.h"
#include "ui.h"

#define HOST        "nwcs.wii.rc24.xyz"
#define WC24_HEADER 0x140
#define MAX_FILE    (256 * 1024)

const char *const dlcnet_region_names[DLCNET_REGIONS] = {"United States", "Europe", "Japan", "Korea"};
static const char *const region_files[DLCNET_REGIONS] = {"us", "eu", "jp", "kr"};

/* The WiiConnect24 key City Folk's DLC is encrypted with (the same for every console and region; it is the key
 * DiiLC and the other DLC downloaders carry). */
static const uint8_t wc24_key[16] = {0xD2, 0xD4, 0x86, 0x5C, 0xB7, 0x9F, 0xDD, 0x9D,
                                     0xAA, 0xD6, 0xC9, 0xD3, 0xB4, 0xED, 0xBC, 0x6C};

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

/* AES-128-OFB: the keystream is the IV encrypted over and over */
static void ofb_decrypt(const uint8_t key[16], const uint8_t iv[16], uint8_t *buf, size_t len)
{
    uint8_t ks[16], next[16];
    memcpy(ks, iv, 16);
    for (size_t i = 0; i < len; i += 16) {
        aes128_ecb_encrypt(key, ks, next);
        memcpy(ks, next, 16);
        size_t n = len - i < 16 ? len - i : 16;
        for (size_t j = 0; j < n; j++)
            buf[i + j] ^= ks[j];
    }
}

void dlcnet_free(dlcnet_set_t *s)
{
    free(s->raw);
    s->raw = NULL, s->raw_len = 0, s->count = 0;
}

bool dlcnet_unpack(const uint8_t *file, size_t len, dlcnet_set_t *out, const char **err)
{
    static const char *const bad = "The server sent something that isn't DLC.";
    dlcnet_free(out);
    *err = bad;
    if (len <= WC24_HEADER || memcmp(file, "WC24", 4) || be32(file + 4) > 1 || len > MAX_FILE) return false;
    size_t n = len - WC24_HEADER;
    uint8_t *u8 = malloc(n);
    if (!u8) {
        *err = "Out of memory.";
        return false;
    }
    memcpy(u8, file + WC24_HEADER, n);
    if (file[0x0C] == 1)
        ofb_decrypt(wc24_key, file + 0x30, u8, n);
    else if (file[0x0C] != 0) {
        free(u8);
        return false;
    }

    bool ok = false;
    /* U8 archive: header (root node offset, header size), then 12-byte nodes (type, name offset, data offset, size) */
    if (n < 0x20 || be32(u8) != 0x55AA382D) goto done;
    uint32_t root = be32(u8 + 4), nodes;
    if (root > n || n - root < 12) goto done;
    nodes = be32(u8 + root + 8);
    if (nodes < 1 || nodes > 64 || (uint64_t)root + (uint64_t)nodes * 12 > n) goto done;
    size_t names = root + (size_t)nodes * 12;
    for (uint32_t i = 1; i < nodes && out->count < DLCNET_MAX_ITEMS; i++) {
        const uint8_t *nd = u8 + root + i * 12;
        uint32_t noff = (nd[1] << 16) | (nd[2] << 8) | nd[3], doff = be32(nd + 4), size = be32(nd + 8);
        if (nd[0] != 0 || size != DLCNET_BITM_SIZE || doff > n || n - doff < size || names + noff >= n) continue;
        const char *nm = (const char *)u8 + names + noff;
        size_t nl = strnlen(nm, n - names - noff);
        if (nl == 0 || nl >= sizeof out->items[0].name || memcmp(u8 + doff, "BITM", 4))
            continue; /* .bmg letters, info.bin */
        dlcnet_item_t *it = &out->items[out->count++];
        memcpy(it->name, nm, nl);
        it->name[nl] = 0;
        memcpy(it->bitm, u8 + doff, DLCNET_BITM_SIZE);
    }
    ok = out->count > 0;
done:
    if (ok)
        out->raw = u8, out->raw_len = n;
    else
        free(u8);
    return ok;
}

typedef struct {
    bool cancel;
} prog_t;

static int on_progress(void *ctx, long long done, long long total)
{
    u32 k = ui_begin();
    k |= ui_page("Download DLC", "B: Cancel");
    int w = 400, x = (ui_screen_w() - w) / 2;
    ui_label(x, 190, 20, 0xECF0F8FF, "Downloading from " HOST "...");
    ui_fill(x, 230, w, 24, 14, 18, 36);
    if (total > 0) ui_fill(x, 230, (int)(w * done / total), 24, 255, 216, 96);
    ui_box(x, 230, w, 24, 90, 108, 170);
    ui_end();
    if (k & UI_B) ((prog_t *)ctx)->cancel = true;
    return ((prog_t *)ctx)->cancel;
}

/* As GodModeWii does it: libogc's net_init() sleeps forever if a start-up is already running (the update check's),
 * so start it asynchronously and poll, letting B leave. */
static bool net_ready(const char **err)
{
    if (net_gethostip()) return true;
    bool started = false;
    u64 began = ticks_to_millisecs(gettime()), quiet_since = began;
    for (;;) {
        u32 k = ui_begin();
        k |= ui_page("Download DLC", "B: Cancel");
        ui_label(ui_screen_w() / 2 - ui_text_w("Connecting to the network...", 20) / 2, 200, 20, 0xECF0F8FF,
                 "Connecting to the network...");
        ui_end();
        u64 now = ticks_to_millisecs(gettime());
        if (k & UI_B) {
            *err = "Cancelled.";
            return false;
        }
        if (now - began > 45000) {
            *err = "Still no connection after 45 seconds. Check the Wii's internet settings.";
            return false;
        }
        s32 st = net_get_status();
        if (st == -EBUSY)
            quiet_since = now;
        else if (st == 0 && net_gethostip())
            return true;
        else if (started) {
            *err = "Couldn't connect to the network. Check the Wii's internet settings.";
            return false;
        } else if (now - quiet_since >= 500) {
            net_init_async(NULL, NULL);
            started = true;
        } /* the update check retries with 50 ms gaps */
    }
}

bool dlcnet_fetch(int region, dlcnet_set_t *out, const char **err)
{
    dlcnet_free(out);
    if (region < 0 || region >= DLCNET_REGIONS) {
        *err = "Unknown region.";
        return false;
    }
    WIIUPDATE_Wait(20000); /* the start-up update check may still be using the network */
    if (!net_ready(err)) return false;

    char url[96];
    snprintf(url, sizeof url, "https://" HOST "/ruu/rvforestdl_%s.enc", region_files[region]);
    prog_t pr = {false};
    char *data = NULL;
    size_t len = 0;
    int r = WIIUPDATE_Get(url, NULL, NULL, &data, &len, MAX_FILE, on_progress, &pr);
    if (r != 0) {
        free(data);
        *err = pr.cancel ? "Cancelled."
                         : "The download failed (no connection to " HOST
                           ", or its certificate wasn't accepted - is the Wii's clock right?).";
        return false;
    }
    bool ok = dlcnet_unpack((const uint8_t *)data, len, out, err);
    free(data);
    return ok;
}

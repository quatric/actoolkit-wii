/* ACToolkit for the Wii: an Animal Crossing save editor (ACCF, Animal Crossing, Doubutsu no Mori e+).
 * A port of ACToolkit (Linux) by imcynic; save reading from GodModeWii. */
#include <ogc/system.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "editors.h"
#include "files.h"
#include "mcard.h"
#include "save.h"
#include "items.h"
#include "ui.h"
#include <wiiupdate.h>

#define VERSION "2.2.0"

typedef enum { SRC_NONE, SRC_FILE, SRC_NAND, SRC_CARD, SRC_DATABIN } src_t;

static ac_save_t g_save;
static src_t g_src;
static int g_chn;
static mc_save_t g_mc;
static const uint8_t *g_pack; /* the built-in pack.bin, or one read from the drive (heap, g_pack_heap) */
static bool g_pack_heap;
static size_t g_packlen;
static uint8_t *g_orig; /* the save exactly as it was opened, for backups */
static size_t g_origlen;
static bool g_backed;    /* g_orig is already on the SD card */
static char g_note[360]; /* what the last save did about a backup, shown in its confirmation */

static void unload(void)
{
    ac_free(&g_save);
    free(g_orig);
    g_orig = NULL;
    g_src = SRC_NONE;
}

static bool opened(ac_save_t *s, src_t src)
{
    unload();
    g_save = *s;
    g_src = src;
    g_backed = false;
    g_origlen = g_save.len;
    g_orig = malloc(g_origlen);
    if (g_orig) memcpy(g_orig, g_save.data, g_origlen);
    char b[400], crc[400];
    int bad = ac_check_all_crc(&g_save, crc, sizeof crc);
    snprintf(b, sizeof b, "%s\n%s", g_save.prof.display_name,
             bad ? "Some checksums don't match (they're fixed when you save):\n" : "All checksums are valid.");
    if (bad) strncat(b, crc, sizeof b - strlen(b) - 1);
    ui_message("Opened", b);
    return true;
}

static void open_file(void)
{
    char path[320], err[120];
    ac_save_t s;
    ac_init(&s);
    if (!browse_file("Open a save (.dat .gci .gcs .bin .sav, or a Wii data.bin)", path, sizeof path)) return;
    ui_busy("Reading the save...");
    if (!load_any(&s, path, err, sizeof err)) {
        ui_message("Can't open", err);
        return;
    }
    bool databin = s.path[0] == 0;
    opened(&s, databin ? SRC_DATABIN : SRC_FILE);
    if (databin)
        ui_message(
            "From a data.bin",
            "This was a Wii save backup. The Wii only accepts a data.bin signed by the console, so this copy can be saved as a plain file (Save as...), not back into the data.bin.");
}

static void open_nand(void)
{
    char paths[4][64], err[120];
    int n = nand_find_accf(paths);
    if (!n) {
        char m[480];
        const char *hint =
            nand_full
                ? "Error -106 means no City Folk save is installed on this NAND (the game has never saved, or it is a different region)."
                : "Error -102 means the IOS permission patch could not be applied, so the app can't read another title's data. Start the app from the Homebrew Channel (its meta.xml asks for full hardware access with <ahb_access/>); if that still fails, relaunch under a cIOS set up for NAND/title access.";
        snprintf(m, sizeof m, "No City Folk save could be opened from the Wii's NAND.\n\n%s\n%s", nand_diag, hint);
        ui_message("NAND", m);
        return;
    }
    static const char *const names[4] = {"ACCF save", "ACCF save", "ACCF save", "ACCF save"};
    const char *m[4];
    char l[4][100];
    for (int i = 0; i < n; i++) {
        snprintf(l[i], sizeof l[i], "%s  %s", names[i], paths[i]);
        m[i] = l[i];
    }
    int r = n == 1 ? 0 : ui_menu("Which save?", m, n, 0);
    if (r < 0) return;
    char full[300];
    snprintf(full, sizeof full, NAND_PREFIX "%s", paths[r]);
    ac_save_t s;
    ac_init(&s);
    ui_busy("Reading the save from the NAND...");
    if (!load_any(&s, full, err, sizeof err)) {
        ui_message("Can't open", err);
        return;
    }
    opened(&s, SRC_NAND);
}

static void card_row(int i, char *out, size_t n, void *ctx)
{
    snprintf(out, n, "%-36.36s %s %uKB", ((mc_save_t *)ctx)[i].name, ((mc_save_t *)ctx)[i].game,
             (unsigned)(((mc_save_t *)ctx)[i].len / 1024));
}

static void open_card(void)
{
    static const char *const slots[] = {"Memory Card Slot A", "Memory Card Slot B"};
    int chn = ui_menu("Memory card", slots, 2, 0);
    if (chn < 0) return;
    static mc_save_t list[MC_MAX];
    char note[80];
    ui_busy("Reading the memory card...");
    int n = mc_scan(chn, list, MC_MAX, note, sizeof note);
    if (n <= 0) {
        ui_message("Memory card", n < 0 ? note : "There's no Animal Crossing save on this card.");
        return;
    }
    int r = ui_list("Animal Crossing saves on the card", n, card_row, list, 0, "A: Open  B: Back", 0, NULL);
    if (r < 0) return;
    size_t len;
    uint8_t *img = mc_read_gci(chn, &list[r], &len);
    if (!img) {
        ui_message("Memory card", "Couldn't read that save.");
        return;
    }
    ac_save_t s;
    ac_init(&s);
    if (!ac_load(&s, img, len, "")) {
        free(img);
        ui_message("Memory card", "That isn't a save this editor knows (unexpected size).");
        return;
    }
    g_chn = chn;
    g_mc = list[r];
    opened(&s, SRC_CARD);
}

static bool pack_set(const char *path, bool show)
{
    size_t len;
    uint8_t *b = read_whole(path, &len);
    if (!b || len < 32 + 408) {
        free(b);
        if (show) ui_message("pack.bin", "That doesn't look like an NPC pack.bin.");
        return false;
    }
    if (g_pack_heap) free((void *)g_pack);
    g_pack = b;
    g_pack_heap = true;
    g_packlen = len;
    if (show) {
        char m[120];
        snprintf(m, sizeof m,
                 "Loaded %u villagers. Replacing a villager now copies their names, catchphrases and outfit.",
                 (unsigned)((len - 32) / 408));
        ui_message("pack.bin", m);
    }
    return true;
}

/* The game's villager data is built in; a pack.bin on the SD card / USB drive (ACToolkit/pack.bin, then the drive's
 * root) replaces it, for modded villager sets. */
static bool pack_auto(void)
{
    char dir[200], path[260];
    if (g_pack_heap) return true;
    if (sd_dir(dir, sizeof dir)) {
        snprintf(path, sizeof path, "%s/pack.bin", dir);
        if (pack_set(path, false)) return true;
    }
    static const char *const roots[] = {"sd:/pack.bin", "usb:/pack.bin", "sd:/apps/actoolkit-wii/pack.bin",
                                        "sd:/Npc/Normal/Setup/pack.bin"};
    for (unsigned i = 0; i < sizeof roots / sizeof *roots; i++)
        if (pack_set(roots[i], false)) return true;
    g_pack = bundled_pack(&g_packlen);
    return g_pack != NULL;
}

static void load_pack(void)
{
    char path[320];
    if (!browse_file("Pick pack.bin (Npc/Normal/Setup)", path, sizeof path)) return;
    pack_set(path, true);
}

/* For the villager editor: the loaded pack.bin, found on the drive or picked now. */
bool pack_ask(const uint8_t **pack, size_t *len)
{
    if (!g_pack) pack_auto();
    *pack = g_pack;
    *len = g_packlen;
    return g_pack != NULL;
}

static void stamp(char *out, size_t n)
{
    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    strftime(out, n, "%Y%m%d-%H%M%S", tm);
}

/* Copy the save as it was opened to ACToolkit/backup-<date>.<ext> on the SD card or USB drive. */
static bool backup_original(bool show)
{
    char dir[200], path[300], st[32];
    if (!g_orig) {
        if (show) ui_message("Backup", "Out of memory, no backup made.");
        return false;
    }
    if (!sd_dir(dir, sizeof dir)) {
        if (show) ui_message("Backup", "No SD card or USB drive is mounted.");
        return false;
    }
    stamp(st, sizeof st);
    snprintf(path, sizeof path, "%s/backup-%s.%s", dir, st,
             ac_is_accf(&g_save)             ? "dat"
             : g_save.container == CT_GCS    ? "gcs"
             : g_save.container == CT_GC_RAW ? "bin"
                                             : "gci");
    if (!write_whole(path, g_orig, g_origlen)) {
        if (show) ui_message("Backup", "Couldn't write the backup file.");
        return false;
    }
    g_backed = true;
    snprintf(g_note, sizeof g_note, "The original was backed up to\n%s", path);
    if (show) {
        char m[360];
        snprintf(m, sizeof m, "The save as it was opened is backed up to\n%s", path);
        ui_message("Backup", m);
    }
    return true;
}

/* Writes data over the NAND save at nandpath (no "nand:" prefix), backing the current one up to the SD card first. */
static bool nand_put(const char *nandpath, const uint8_t *data, size_t len)
{
    char dir[200], bk[300], stampb[32];
    int err, e2;
    size_t olen;
    g_note[0] = 0;
    uint8_t *old = nand_read(nandpath, &olen, &e2);
    if (!old) {
        ui_message("Save", "Can't reach the save on the NAND, nothing was written.");
        return false;
    }
    if (sd_dir(dir, sizeof dir)) {
        stamp(stampb, sizeof stampb);
        snprintf(bk, sizeof bk, "%s/RVFOREST-%s.bak", dir, stampb);
        if (write_whole(bk, old, olen)) {
            snprintf(g_note, sizeof g_note, "The old save was backed up to\n%s", bk);
        } else if (!ui_confirm("No backup", "The backup could not be written. Write the save anyway?")) {
            free(old);
            return false;
        }
    } else if (!ui_confirm("No backup", "There's no SD card or USB drive to back the old save up to. Write anyway?")) {
        free(old);
        return false;
    }
    bool same = olen == len;
    free(old);
    if (!same) {
        ui_message("Save",
                   "The save on the NAND is a different size from the one being written, so nothing was written.");
        return false;
    }
    if (!g_note[0]) snprintf(g_note, sizeof g_note, "No backup was made.");
    if (!nand_write(nandpath, data, len, &err)) {
        char m[200];
        snprintf(m, sizeof m,
                 "Writing to the NAND failed (error %d). %sUse Save as... to put it on the SD card instead.", err,
                 err == -102 ? "This IOS doesn't let the app write to the save folder. " : "");
        ui_message("Save", m);
        return false;
    }
    uint8_t *chk =
        nand_read(nandpath, &olen, &e2); /* read it back: a bad write would otherwise only show up in the game */
    bool good = chk && olen == len && !memcmp(chk, data, len);
    free(chk);
    if (!good) {
        ui_message(
            "Save",
            "The NAND didn't keep what was written (it reads back different). Restore the backup before starting the game.");
        return false;
    }
    return true;
}

/* Lists the byte ranges that differ from the save as it was opened (checksums included once saved or prepared). */
static void show_changes(void)
{
    char m[700];
    size_t o = 0, n = 0;
    if (!g_orig || g_origlen != g_save.len) {
        ui_message("What changed", "No original to compare with.");
        return;
    }
    bool mod = g_save.modified;
    ac_prepare(&g_save);
    g_save.modified = mod; /* refreshing the checksums to compare isn't an edit */
    for (size_t i = 0; i < g_save.len;) {
        if (g_save.data[i] == g_orig[i]) {
            i++;
            continue;
        }
        size_t a = i, last = i;
        for (i++; i < g_save.len && i - last < 8; i++)
            if (g_save.data[i] != g_orig[i]) last = i;
        n++;
        if (n <= 14) o += snprintf(m + o, sizeof m - o, "%06X +%u\n", (unsigned)a, (unsigned)(last - a + 1));
    }
    if (!n)
        snprintf(m, sizeof m, "Nothing differs from the save as opened.");
    else
        snprintf(m + o, sizeof m - o, "%u range(s) in all", (unsigned)n);
    ui_message("What changed", m);
}

static bool save_nand(void)
{
    ac_prepare(&g_save);
    if (!nand_put(g_save.path + strlen(NAND_PREFIX), g_save.data, g_save.len)) return false;
    g_save.modified = false;
    return true;
}

static bool save_card(void)
{
    const char *err = "";
    ac_prepare(&g_save);
    if (!mc_write_gci(g_chn, &g_mc, g_save.data, g_save.len, &err)) {
        ui_message("Save", err);
        return false;
    }
    g_save.modified = false;
    return true;
}

/* DLC items with no DLC slot crash the game where they lie: say where before writing (EZ_DLC_Install's check) */
static bool dlc_guard(void)
{
    static char rep[700];
    int n = ac_dlc_orphans(&g_save, rep, sizeof rep);
    if (!n) return true;
    char m[900];
    snprintf(m, sizeof m,
             "%d DLC item(s) are in the save with no DLC slot holding them; the game will likely crash or "
             "freeze when it meets them. Add the item in DLC (-) or remove it.\n\n%.600s\nSave anyway?",
             n, rep);
    return ui_confirm("DLC check", m);
}

static void save_as(void)
{
    if (!dlc_guard()) return;
    char dir[200], name[40], path[260];
    if (!sd_dir(dir, sizeof dir)) {
        ui_message("Save as", "No SD card or USB drive is mounted.");
        return;
    }
    snprintf(name, sizeof name, "%s",
             ac_is_accf(&g_save)             ? "RVFOREST.DAT"
             : g_save.container == CT_GC_RAW ? "save.bin"
                                             : "save.gci");
    if (!ui_text("File name (saved in ACToolkit/)", name, 30) || !name[0]) return;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    /* a NAND or memory card save keeps saving to where it came from, and stays unsaved there */
    char keep[sizeof g_save.path];
    bool mod = g_save.modified;
    memcpy(keep, g_save.path, sizeof keep);
    if (ac_save(&g_save, path)) {
        if (g_src == SRC_NAND || g_src == SRC_CARD) {
            memcpy(g_save.path, keep, sizeof keep);
            g_save.modified = mod;
        }
        char m[300];
        snprintf(m, sizeof m, "Saved to\n%s", path);
        ui_message("Save as", m);
    } else
        ui_message("Save as", "Couldn't write the file.");
}

static void do_save(void)
{
    bool ok = false;
    if (g_src != SRC_NONE && g_src != SRC_DATABIN && !dlc_guard()) return; /* the others go through save_as */
    switch (g_src) {
    case SRC_NAND:
        ok = save_nand();
        break;
    case SRC_CARD:
    case SRC_FILE:
        if (!g_backed && !backup_original(false) &&
            !ui_confirm("No backup", "Couldn't back up the original save. Write anyway?"))
            return;
        if (g_src == SRC_CARD) {
            ok = save_card();
            break;
        }
        ok = ac_save(&g_save, NULL);
        if (!ok) ui_message("Save", "Couldn't write the file.");
        break;
    default:
        save_as();
        return;
    }
    if (ok) {
        char m[440];
        snprintf(m, sizeof m, "Saved. Checksums updated.\n\n%s", g_note[0] ? g_note : "No backup was made.");
        ui_message("Save", m);
    }
}

/* Puts a backup made by this app (ACToolkit/backup-*, RVFOREST-*.bak) back on the NAND or a memory card, or opens it.
 */
static void restore_backup(void)
{
    char dir[200], start[210], path[320], m[400];
    if (!sd_dir(dir, sizeof dir)) {
        ui_message("Restore", "No SD card or USB drive is mounted.");
        return;
    }
    snprintf(start, sizeof start, "%s/", dir);
    if (!browse_file_at("Pick a backup", start, path, sizeof path)) return;
    size_t len;
    uint8_t *img = read_whole(path, &len);
    ac_save_t t;
    ac_init(&t);
    if (!img || !ac_load(&t, img, len, "")) {
        free(img);
        ui_message("Restore", "That isn't a save backup this editor knows.");
        return;
    }
    bool accf = ac_is_accf(&t);
    static const char *const dest_accf[] = {"Write it back to the Wii NAND", "Open it in the editor"};
    static const char *const dest_gc[] = {"Write it back to a memory card", "Open it in the editor"};
    int d = ui_menu(accf ? "Restore this backup" : "Restore this backup", accf ? dest_accf : dest_gc, 2, 0);
    if (d < 0) {
        ac_free(&t);
        return;
    }
    if (d == 1) { /* an editable copy; Save as... puts it somewhere */
        if (g_src != SRC_NONE && g_save.modified &&
            !ui_confirm("Unsaved changes", "Close the open save without saving?")) {
            ac_free(&t);
            return;
        }
        t.path[0] = 0;
        opened(&t, SRC_DATABIN);
        return;
    }
    if (accf) {
        char paths[4][64];
        int n = nand_find_accf(paths);
        if (!n) {
            ac_free(&t);
            snprintf(m, sizeof m, "No City Folk save could be opened on the NAND.\n\n%s", nand_diag);
            ui_message("Restore", m);
            return;
        }
        const char *names[4];
        for (int i = 0; i < n; i++)
            names[i] = paths[i];
        int r = n == 1 ? 0 : ui_menu("Which save to replace?", names, n, 0);
        if (r < 0) {
            ac_free(&t);
            return;
        }
        snprintf(m, sizeof m, "Replace the NAND save\n%s\nwith this backup? The current one is backed up first.",
                 paths[r]);
        if (!ui_confirm("Restore", m) || !nand_put(paths[r], t.data, t.len)) {
            ac_free(&t);
            return;
        }
        snprintf(m, sizeof m, "Restored.\n\n%s", g_note);
        ui_message("Restore", m);
        ac_free(&t);
        return;
    }
    /* the card holds the .gci (header + data): a .gcs carries one after its 0x110 byte header, a raw 2 MB image doesn't
     */
    size_t gci_at = t.container == CT_GCS ? 0x110 : 0;
    if (t.container == CT_GC_RAW) {
        ac_free(&t);
        ui_message(
            "Restore",
            "A raw 2 MB card image can't be written over a single save. Open it in the editor and use Save as... instead.");
        return;
    }
    static const char *const slots[] = {"Memory Card Slot A", "Memory Card Slot B"};
    int chn = ui_menu("Memory card", slots, 2, 0);
    if (chn < 0) {
        ac_free(&t);
        return;
    }
    static mc_save_t list[MC_MAX];
    char note[80];
    ui_busy("Reading the memory card...");
    int n = mc_scan(chn, list, MC_MAX, note, sizeof note);
    if (n <= 0) {
        ac_free(&t);
        ui_message("Memory card", n < 0 ? note : "There's no Animal Crossing save on this card to replace.");
        return;
    }
    int r = ui_list("Which save to replace?", n, card_row, list, 0, "A: Replace  B: Back", 0, NULL);
    if (r < 0) {
        ac_free(&t);
        return;
    }
    if (!ui_confirm(
            "Restore",
            "Replace that save on the card with this backup? The current one is copied to the SD card first.")) {
        ac_free(&t);
        return;
    }
    size_t olen;
    uint8_t *cur = mc_read_gci(chn, &list[r], &olen);
    char bk[300], st[32];
    stamp(st, sizeof st);
    snprintf(bk, sizeof bk, "%s/before-restore-%s.gci", dir, st);
    if (!cur || !write_whole(bk, cur, olen)) {
        free(cur);
        if (!ui_confirm("No backup", "The current save could not be backed up. Write anyway?")) {
            ac_free(&t);
            return;
        }
        snprintf(g_note, sizeof g_note, "No backup of the replaced save was made.");
    } else {
        free(cur);
        snprintf(g_note, sizeof g_note, "The replaced save was backed up to\n%s", bk);
    }
    const char *err = "";
    if (!mc_write_gci(chn, &list[r], t.data + gci_at, t.len - gci_at, &err))
        ui_message("Restore", err);
    else {
        snprintf(m, sizeof m, "Restored.\n\n%s", g_note);
        ui_message("Restore", m);
    }
    ac_free(&t);
}

/* Looks for a newer release at start-up (B skips). True when one was installed and the app should exit. */
static bool update_check(void)
{
    if (WIIUPDATE_Start("quatric", "actoolkit-wii", VERSION) != 0) return false;
    for (int f = 0; WIIUPDATE_State() == WIIUPDATE_CHECKING && f < 60 * 15; f++) {
        u32 k = ui_begin();
        k |= ui_page("ACToolkit for Wii " VERSION, "B: Skip");
        ui_label(ui_screen_w() / 2 - ui_text_w("Checking for updates...", 20) / 2, 200, 20, 0xECF0F8FF,
                 "Checking for updates...");
        ui_end();
        if (k & UI_B) {
            WIIUPDATE_Cancel();
            return false;
        }
    }
    if (WIIUPDATE_State() != WIIUPDATE_AVAILABLE) return false;
    char m[240];
    snprintf(m, sizeof m, "%s%s", WIIUPDATE_Message(),
             WIIUPDATE_CanInstall() ? "\n\nInstall it now over this copy?" : "\n\nGet it from the releases page.");
    if (!WIIUPDATE_CanInstall() || !ui_confirm("Update available", m) || WIIUPDATE_Install() != 0) return false;
    while (WIIUPDATE_InstallState() == WIIUPDATE_INSTALL_DOWNLOADING ||
           WIIUPDATE_InstallState() == WIIUPDATE_INSTALL_EXTRACTING) {
        ui_begin();
        ui_page("Updating", "");
        int w = 400, x = (ui_screen_w() - w) / 2, pr = WIIUPDATE_Progress();
        ui_label(x, 190, 20, 0xECF0F8FF, "%s",
                 WIIUPDATE_InstallState() == WIIUPDATE_INSTALL_DOWNLOADING ? "Downloading..." : "Unpacking...");
        ui_fill(x, 230, w, 24, 14, 18, 36);
        ui_fill(x, 230, w * pr / 100, 24, 255, 216, 96);
        ui_box(x, 230, w, 24, 90, 108, 170);
        ui_end();
    }
    if (WIIUPDATE_InstallState() == WIIUPDATE_INSTALL_DONE) return true;
    snprintf(m, sizeof m, "The update failed (%s). This copy is unchanged.", WIIUPDATE_InstallError());
    ui_message("Update", m);
    return false;
}

static void quit_app(void)
{
    if (g_src != SRC_NONE && g_save.modified && !ui_confirm("Unsaved changes", "Quit without saving?")) return;
    mc_shutdown();
    ui_shutdown();
    exit(0);
}

int main(int argc, char **argv)
{
    static const char *const update_files[] = {"boot.dol", "meta.xml", "icon.png", NULL};
    ui_init();
    files_init();
    pack_auto();
    if (argc > 0 && argv[0]) WIIUPDATE_SetAppPath(argv[0]);
    WIIUPDATE_SetUpdateFiles(update_files);
    if (update_check()) {
        ui_message("Updated", "ACToolkit for Wii was updated. Start it again from the Homebrew Channel.");
        ui_shutdown();
        exit(0);
    }
    ui_message(
        "ACToolkit for Wii " VERSION,
        "Animal Crossing save editor for City Folk, Animal Crossing (GameCube), AC Deluxe and Doubutsu no Mori e+.\n\n"
        "A port of ACToolkit (Linux).\n\n"
        "Point at the screen and press A, or use the D-pad. B goes back. The buttons along the bottom show what the other Wii Remote buttons do.");
    for (;;) {
        static const char *const nofile[] = {"Open a save from SD / USB",
                                             "Open City Folk from the Wii NAND",
                                             "Open from a GameCube memory card",
                                             "Load a different pack.bin (villager data)",
                                             "Restore a backup",
                                             "Quit"};
        static const char *const loaded[] = {"Player",
                                             "Town",
                                             "Shops and storage",
                                             "Houses",
                                             "Villagers",
                                             "Stalk market",
                                             "Collections (museum, encyclopedia)",
                                             "Downloadable content",
                                             "Tools",
                                             "Save",
                                             "Save as...",
                                             "Back up the original save",
                                             "Restore a backup",
                                             "What changed",
                                             "Open another save",
                                             "Quit"};
        char title[160];
        if (g_src == SRC_NONE) {
            int r = ui_menu("ACToolkit for Wii", nofile, 6, 0);
            if (r == 0)
                open_file();
            else if (r == 1)
                open_nand();
            else if (r == 2)
                open_card();
            else if (r == 3)
                load_pack();
            else if (r == 4)
                restore_backup();
            else if (r == 5 || r == -1)
                quit_app();
            continue;
        }
        snprintf(title, sizeof title, "%s%s", g_save.prof.display_name, g_save.modified ? "  *modified*" : "");
        static int cur;
        int r = ui_menu(title, loaded, 16, cur);
        if (r >= 0) cur = r;
        switch (r) {
        case 0:
            ed_player(&g_save);
            break;
        case 1:
            ed_town(&g_save);
            break;
        case 2:
            ed_storage(&g_save);
            break;
        case 3:
            ed_houses(&g_save);
            break;
        case 4:
            ed_villagers(&g_save, g_pack, g_packlen);
            break;
        case 5:
            ed_stalk(&g_save);
            break;
        case 6:
            ed_collections(&g_save);
            break;
        case 7:
            ed_dlc(&g_save);
            break;
        case 8:
            ed_tools(&g_save, g_orig, g_origlen);
            break;
        case 9:
            do_save();
            break;
        case 10:
            save_as();
            break;
        case 11:
            backup_original(true);
            break;
        case 12:
            restore_backup();
            break;
        case 13:
            show_changes();
            break;
        case 14:
            if (!g_save.modified || ui_confirm("Unsaved changes", "Close this save without saving?")) unload();
            break;
        case 15:
        case -1:
            quit_app();
            break;
        }
    }
}

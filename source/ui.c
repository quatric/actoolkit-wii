/* Console UI: see ui.h. */
#include "ui.h"

#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wiiuse/wpad.h>

#define MARGIN_X 24
#define MARGIN_Y 16
#define FONT_W 8
#define FONT_H 16

static GXRModeObj *rmode;
static uint32_t *xfb;
static int cols, rows, sw, sh;
static u32 held_now, prev_held;
static int repeat_frames;

void ui_init(void)
{
    VIDEO_Init();
    WPAD_Init();
    PAD_Init();
    WPAD_SetDataFormat(WPAD_CHAN_ALL, WPAD_FMT_BTNS_ACC_IR);
    rmode = VIDEO_GetPreferredMode(NULL);
    xfb = (uint32_t *)MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
    VIDEO_Configure(rmode);
    VIDEO_ClearFrameBuffer(rmode, xfb, COLOR_BLACK);
    VIDEO_SetNextFramebuffer(xfb);
    VIDEO_SetBlack(false);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (rmode->viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();
    sw = rmode->fbWidth;
    sh = rmode->xfbHeight;
    CON_Init(xfb, MARGIN_X, MARGIN_Y, sw - 2 * MARGIN_X, sh - 2 * MARGIN_Y, sw * VI_DISPLAY_PIX_SZ);
    cols = (sw - 2 * MARGIN_X) / FONT_W;
    rows = (sh - 2 * MARGIN_Y) / FONT_H;
}

void ui_shutdown(void)
{
    for (int ch = 0; ch < WPAD_MAX_WIIMOTES; ch++) WPAD_Disconnect(ch);
}

int ui_cols(void) { return cols; }
int ui_rows(void) { return rows; }
int ui_screen_w(void) { return sw; }
int ui_screen_h(void) { return sh; }
int ui_px_x(int col) { return MARGIN_X + col * FONT_W; }
int ui_px_y(int row) { return MARGIN_Y + row * FONT_H; }

/* ---------------------------------------------------------------- input */

static u32 read_buttons(void)
{
    u32 out = 0;
    WPAD_ScanPads();
    PAD_ScanPads();
    for (int ch = 0; ch < 4; ch++) {
        u32 type;
        if (WPAD_Probe(ch, &type) != WPAD_ERR_NONE) continue;
        WPADData *d = WPAD_Data(ch);
        u32 b = d->btns_h;
        if (d->exp.type == WPAD_EXP_CLASSIC) {
            u32 c = d->exp.classic.btns;
            if (c & CLASSIC_CTRL_BUTTON_A) out |= UI_A;
            if (c & CLASSIC_CTRL_BUTTON_B) out |= UI_B;
            if (c & CLASSIC_CTRL_BUTTON_X) out |= UI_ONE;
            if (c & CLASSIC_CTRL_BUTTON_Y) out |= UI_TWO;
            if (c & CLASSIC_CTRL_BUTTON_UP) out |= UI_UP;
            if (c & CLASSIC_CTRL_BUTTON_DOWN) out |= UI_DOWN;
            if (c & CLASSIC_CTRL_BUTTON_LEFT) out |= UI_LEFT;
            if (c & CLASSIC_CTRL_BUTTON_RIGHT) out |= UI_RIGHT;
            if (c & (CLASSIC_CTRL_BUTTON_PLUS | CLASSIC_CTRL_BUTTON_FULL_R)) out |= UI_PLUS;
            if (c & (CLASSIC_CTRL_BUTTON_MINUS | CLASSIC_CTRL_BUTTON_FULL_L)) out |= UI_MINUS;
            if (c & CLASSIC_CTRL_BUTTON_HOME) out |= UI_HOME;
        } else {
            if (b & WPAD_BUTTON_A) out |= UI_A;
            if (b & WPAD_BUTTON_B) out |= UI_B;
            if (b & WPAD_BUTTON_PLUS) out |= UI_PLUS;
            if (b & WPAD_BUTTON_MINUS) out |= UI_MINUS;
            if (b & WPAD_BUTTON_1) out |= UI_ONE;
            if (b & WPAD_BUTTON_2) out |= UI_TWO;
            if (b & WPAD_BUTTON_HOME) out |= UI_HOME;
            u32 up = WPAD_BUTTON_UP, dn = WPAD_BUTTON_DOWN, lf = WPAD_BUTTON_LEFT, rt = WPAD_BUTTON_RIGHT;
            if (d->exp.type == WPAD_EXP_NUNCHUK) {   /* held upright: the D-pad is the D-pad */
                if (b & up) out |= UI_UP;
                if (b & dn) out |= UI_DOWN;
                if (b & lf) out |= UI_LEFT;
                if (b & rt) out |= UI_RIGHT;
            } else {                                /* held sideways: the remote's "up" points screen-left */
                if (b & up) out |= UI_LEFT;
                if (b & lf) out |= UI_DOWN;
                if (b & dn) out |= UI_RIGHT;
                if (b & rt) out |= UI_UP;
            }
        }
    }
    u16 g = 0;
    for (int ch = 0; ch < 4; ch++) g |= PAD_ButtonsHeld(ch);
    if (g & PAD_BUTTON_A) out |= UI_A;
    if (g & PAD_BUTTON_B) out |= UI_B;
    if (g & PAD_BUTTON_X) out |= UI_ONE;
    if (g & PAD_BUTTON_Y) out |= UI_TWO;
    if (g & PAD_BUTTON_UP) out |= UI_UP;
    if (g & PAD_BUTTON_DOWN) out |= UI_DOWN;
    if (g & PAD_BUTTON_LEFT) out |= UI_LEFT;
    if (g & PAD_BUTTON_RIGHT) out |= UI_RIGHT;
    if (g & PAD_TRIGGER_R) out |= UI_PLUS;
    if (g & PAD_TRIGGER_L) out |= UI_MINUS;
    if (g & PAD_BUTTON_START) out |= UI_HOME;
    return out;
}

u32 ui_poll(void)
{
    VIDEO_WaitVSync();
    held_now = read_buttons();
    u32 pressed = held_now & ~prev_held;
    u32 dirs = held_now & UI_ANY_DIR;
    if (dirs && dirs == (prev_held & UI_ANY_DIR)) {
        repeat_frames++;
        if (repeat_frames >= 18 && (repeat_frames - 18) % 3 == 0) pressed |= dirs;
    } else repeat_frames = 0;
    prev_held = held_now;
    return pressed;
}

u32 ui_held(void) { return held_now; }

u32 ui_wait(void)
{
    u32 p;
    while (!(p = ui_poll())) {}
    return p;
}

/* ---------------------------------------------------------------- text */

void ui_ascii(char *dst, size_t n, const char *s)
{
    size_t o = 0;
    for (const uint8_t *p = (const uint8_t *)s; *p && o + 1 < n; p++) {
        if (*p < 0x80) dst[o++] = (*p >= 0x20 || *p == '\n') ? *p : '?';
        else if (*p >= 0xC0) dst[o++] = '?';   /* one '?' per character, not per byte */
    }
    dst[o] = 0;
}

void ui_put(const char *fmt, ...)
{
    char raw[512], out[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(raw, sizeof raw, fmt, ap);
    va_end(ap);
    ui_ascii(out, sizeof out, raw);
    fputs(out, stdout);
}

void ui_clear(void) { printf("\x1b[2J\x1b[1;1H"); }
void ui_at(int row, int col) { printf("\x1b[%d;%dH", row + 1, col + 1); }
void ui_color(int fg, bool bold) { printf("\x1b[%d;%dm", 30 + fg, bold ? 1 : 0); }
void ui_reverse(bool on) { printf(on ? "\x1b[47m\x1b[30m" : "\x1b[40m\x1b[37m"); }
void ui_reset(void) { printf("\x1b[0m\x1b[40m\x1b[37m"); }

void ui_header(const char *title)
{
    ui_clear();
    ui_color(6, true);
    ui_put("%-*.*s\n", cols, cols, title);
    ui_reset();
    for (int i = 0; i < cols; i++) putchar('-');
}

void ui_footer(const char *hint)
{
    ui_at(rows - 1, 0);
    ui_color(3, false);
    ui_put("%-*.*s", cols - 1, cols - 1, hint);
    ui_reset();
}

/* ---------------------------------------------------------------- pixels */

static uint32_t yuy2(int r, int g, int b)
{
    int y = (299 * r + 587 * g + 114 * b) / 1000;
    int u = 128 + (-169 * r - 331 * g + 500 * b) / 1000;
    int v = 128 + (500 * r - 419 * g - 81 * b) / 1000;
    if (y > 255) y = 255;
    if (u < 0) u = 0;
    if (u > 255) u = 255;
    if (v < 0) v = 0;
    if (v > 255) v = 255;
    return (uint32_t)y << 24 | (uint32_t)u << 16 | (uint32_t)y << 8 | (uint32_t)v;
}

void ui_rect(int x, int y, int w, int h, int r, int g, int b)
{
    x &= ~1;
    w = (w + 1) & ~1;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > sw) w = sw - x;
    if (y + h > sh) h = sh - y;
    if (w <= 0 || h <= 0) return;
    uint32_t px = yuy2(r, g, b);
    for (int j = 0; j < h; j++) {
        uint32_t *row = xfb + ((y + j) * sw + x) / 2;
        for (int i = 0; i < w / 2; i++) row[i] = px;
    }
}

/* ---------------------------------------------------------------- widgets */

static void wrap_print(const char *text, int width, int maxrows)
{
    char line[256];
    int r = 0;
    for (const char *p = text; *p && r < maxrows;) {
        int n = 0, last_space = -1;
        while (p[n] && p[n] != '\n' && n < width) {
            if (p[n] == ' ') last_space = n;
            n++;
        }
        if (p[n] && p[n] != '\n' && last_space > 0) n = last_space;
        memcpy(line, p, n);
        line[n] = 0;
        ui_put("%s\n", line);
        p += n;
        if (*p == ' ' || *p == '\n') p++;
        r++;
    }
}

void ui_message(const char *title, const char *text)
{
    ui_header(title);
    ui_put("\n");
    wrap_print(text, cols - 2, rows - 6);
    ui_footer("A: OK");
    for (;;) {
        u32 k = ui_wait();
        if (k & (UI_A | UI_B | UI_HOME)) break;
    }
}

bool ui_confirm(const char *title, const char *text)
{
    ui_header(title);
    ui_put("\n");
    wrap_print(text, cols - 2, rows - 6);
    ui_footer("A: Yes   B: No");
    for (;;) {
        u32 k = ui_wait();
        if (k & UI_A) return true;
        if (k & (UI_B | UI_HOME)) return false;
    }
}

void ui_busy(const char *text)
{
    ui_header("Please wait");
    ui_put("\n%s\n", text);
}

int ui_list(const char *title, int count, ui_row_fn row, void *ctx, int cur, const char *hint, u32 extra, u32 *key)
{
    int per = rows - 4;
    if (per < 3) per = 3;
    if (cur < 0 || cur >= count) cur = 0;
    int top = cur - per / 2;
    char buf[160];
    if (key) *key = 0;
    for (;;) {
        if (top > count - per) top = count - per;
        if (top < 0) top = 0;
        if (cur < top) top = cur;
        if (cur >= top + per) top = cur - per + 1;
        ui_header(title);
        ui_put("\n");
        for (int i = top; i < top + per && i < count; i++) {
            buf[0] = 0;
            row(i, buf, sizeof buf, ctx);
            ui_reverse(i == cur);
            ui_put("%c%-*.*s", i == cur ? '>' : ' ', cols - 2, cols - 2, buf);
            ui_reset();
            ui_put("\n");
        }
        if (!count) ui_put("  (nothing here)\n");
        char foot[160];
        snprintf(foot, sizeof foot, "%s%s%d/%d", hint ? hint : "A: Select  B: Back", "   ", count ? cur + 1 : 0, count);
        ui_footer(foot);
        u32 k = ui_wait();
        if (k & UI_UP) cur = cur > 0 ? cur - 1 : count - 1;
        else if (k & UI_DOWN) cur = cur + 1 < count ? cur + 1 : 0;
        else if (k & UI_LEFT) cur = cur - per > 0 ? cur - per : 0;
        else if (k & UI_RIGHT) cur = cur + per < count ? cur + per : count - 1;
        else if (k & UI_A) { if (count) return cur; }
        else if (k & (UI_B | UI_HOME)) return -1;
        else if (k & extra) {
            if (key) *key = k & extra;
            return count ? cur : 0;
        }
        if (cur < 0) cur = 0;
    }
}

static void menu_row(int i, char *out, size_t n, void *ctx)
{
    snprintf(out, n, "%s", ((const char *const *)ctx)[i]);
}

int ui_menu(const char *title, const char *const *items, int count, int start)
{
    return ui_list(title, count, menu_row, (void *)items, start, "A: Select  B: Back", 0, NULL);
}

bool ui_choice(const char *title, const char *const *names, int count, int *val)
{
    int r = ui_list(title, count, menu_row, (void *)names, *val, "A: Choose  B: Cancel", 0, NULL);
    if (r < 0) return false;
    *val = r;
    return true;
}

bool ui_number(const char *title, const char *label, int64_t *val, int64_t min, int64_t max)
{
    int64_t v = *val;
    for (;;) {
        ui_header(title);
        ui_put("\n%s\n\n", label);
        ui_color(3, true);
        ui_put("   %lld\n\n", (long long)v);
        ui_reset();
        ui_put("Range %lld .. %lld\n\n", (long long)min, (long long)max);
        ui_put("Up/Down +-1    Left/Right +-10\n+/- +-1000    1: max    2: min\n");
        ui_footer("A: OK  B: Cancel");
        u32 k = ui_wait();
        if (k & UI_UP) v++;
        if (k & UI_DOWN) v--;
        if (k & UI_RIGHT) v += 10;
        if (k & UI_LEFT) v -= 10;
        if (k & UI_PLUS) v += 1000;
        if (k & UI_MINUS) v -= 1000;
        if (k & UI_ONE) v = max;
        if (k & UI_TWO) v = min;
        if (v < min) v = min;
        if (v > max) v = max;
        if (k & UI_A) { *val = v; return true; }
        if (k & (UI_B | UI_HOME)) return false;
    }
}

bool ui_hex(const char *title, const char *label, uint32_t *val, int digits)
{
    uint32_t v = *val;
    int pos = 0;
    for (;;) {
        ui_header(title);
        ui_put("\n%s\n\n   0x", label);
        for (int i = 0; i < digits; i++) {
            ui_reverse(i == pos);
            ui_put("%X", (v >> ((digits - 1 - i) * 4)) & 0xF);
            ui_reset();
        }
        ui_put("\n\nLeft/Right: digit   Up/Down: change   +/-: +-0x100\n");
        ui_footer("A: OK  B: Cancel");
        u32 k = ui_wait();
        int sh_ = (digits - 1 - pos) * 4;
        if (k & UI_LEFT) pos = pos > 0 ? pos - 1 : digits - 1;
        if (k & UI_RIGHT) pos = pos + 1 < digits ? pos + 1 : 0;
        if (k & UI_UP) v = (v & ~(0xFu << sh_)) | ((((v >> sh_) + 1) & 0xF) << sh_);
        if (k & UI_DOWN) v = (v & ~(0xFu << sh_)) | ((((v >> sh_) - 1) & 0xF) << sh_);
        if (k & UI_PLUS) v += 0x100;
        if (k & UI_MINUS) v -= 0x100;
        if (digits < 8) v &= (1u << (digits * 4)) - 1;
        if (k & UI_A) { *val = v; return true; }
        if (k & (UI_B | UI_HOME)) return false;
    }
}

/* An on-screen keyboard: printable ASCII in a grid, then DEL and OK. */
bool ui_text(const char *title, char *buf, int maxchars)
{
    enum { GW = 16, N = 95 + 2 };
    int cur = 'A' - 0x20, len = 0;
    char text[96];
    ui_ascii(text, sizeof text, buf);
    len = strlen(text);
    if (len > maxchars) { text[maxchars] = 0; len = maxchars; }
    for (;;) {
        ui_header(title);
        ui_put("\n");
        ui_color(3, true);
        ui_put("  [%s", text);
        ui_reverse(true);
        ui_put(" ");
        ui_reset();
        ui_color(3, true);
        ui_put("]  %d/%d\n\n", len, maxchars);
        ui_reset();
        for (int i = 0; i < N; i++) {
            if (i % GW == 0) ui_put("  ");
            ui_reverse(i == cur);
            if (i < 95) ui_put(" %c ", 0x20 + i);
            else ui_put(i == 95 ? "DEL" : " OK");
            ui_reset();
            ui_put(" ");
            if (i % GW == GW - 1) ui_put("\n\n");
        }
        ui_put("\n\n  A: type   B: delete   2: space   +: done   -: cancel\n");
        u32 k = ui_wait();
        if (k & UI_LEFT) cur = cur > 0 ? cur - 1 : N - 1;
        if (k & UI_RIGHT) cur = cur + 1 < N ? cur + 1 : 0;
        if (k & UI_UP) cur = cur - GW >= 0 ? cur - GW : cur;
        if (k & UI_DOWN) cur = cur + GW < N ? cur + GW : cur;
        if (k & UI_TWO) { if (len < maxchars) text[len++] = ' ', text[len] = 0; }
        if (k & UI_B) { if (len) text[--len] = 0; }
        if (k & UI_A) {
            if (cur < 95) { if (len < maxchars) text[len++] = 0x20 + cur, text[len] = 0; }
            else if (cur == 95) { if (len) text[--len] = 0; }
            else { strcpy(buf, text); return true; }
        }
        if (k & UI_PLUS) { strcpy(buf, text); return true; }
        if (k & (UI_MINUS | UI_HOME)) return false;
    }
}

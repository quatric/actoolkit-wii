/* GUI: see ui.h. GX 2D with the Wii system font, double-buffered, one frame per vertical sync. */
#include "ui.h"

#include <input_wii.h>
#include <ctype.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wiiosk.h>

#include "osk_internal.h" /* libwiiosk's font atlas and glyph metrics */
#include <wiiuse/wpad.h>

#define FIFO_SIZE        (256 * 1024)
#define TITLE_H          40
#define FOOT_H           38
#define RGBA(r, g, b, a) ((u32)(r) << 24 | (u32)(g) << 16 | (u32)(b) << 8 | (u32)(a))

static const u32 C_TEXT = RGBA(236, 240, 248, 255), C_DIM = RGBA(150, 162, 188, 255),
                 C_ACCENT = RGBA(255, 216, 96, 255);

static GXRModeObj *rmode;
static void *xfbs[2];
static int fb;
static int sw = 640, sh = 480;
static GXTexObj fonttex;
static int mode = -1; /* 0 flat colours, 1 font texture */
static u32 held_now, prev_held, frame_k;
static int repeat_frames;
static bool ptr_mode, saw_ptr;

int ui_screen_w(void)
{
    return sw;
}
int ui_screen_h(void)
{
    return sh;
}
u32 ui_held(void)
{
    return held_now;
}

/* ---------------------------------------------------------------- GX */

static void set_mode(int m)
{
    if (m == mode) return;
    mode = m;
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    if (m == 1) {
        GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
        GX_SetNumTexGens(1);
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
        GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    } else {
        GX_SetNumTexGens(0);
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    }
}

static void gx_state(void)
{
    Mtx44 proj;
    Mtx mv;
    guOrtho(proj, 0, sh, 0, sw, 0, 1);
    GX_LoadProjectionMtx(proj, GX_ORTHOGRAPHIC);
    GX_SetViewport(0, 0, sw, sh, 0, 1);
    GX_SetScissor(0, 0, sw, sh);
    GX_SetDispCopyYScale(GX_GetYScaleFactor(sh, rmode->xfbHeight));
    GX_SetDispCopySrc(0, 0, sw, sh);
    GX_SetDispCopyDst(sw, rmode->xfbHeight);
    GX_SetCopyFilter(rmode->aa, rmode->sample_pattern, GX_TRUE, rmode->vfilter);
    GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_S16, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_POS, GX_POS_XY, GX_F32, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GX_SetTexCoordScaleManually(GX_TEXCOORD0, GX_FALSE, 0, 0);
    GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GX_SetCullMode(GX_CULL_NONE);
    GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
    GX_SetColorUpdate(GX_TRUE);
    GX_SetNumChans(1);
    GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_VTX, GX_SRC_VTX, 0, GX_DF_NONE, GX_AF_NONE);
    guMtxIdentity(mv);
    guMtxTransApply(mv, mv, 0.4, 0.4, 0);
    GX_LoadPosMtxImm(mv, GX_PNMTX0);
    GX_LoadTexObj(&fonttex, GX_TEXMAP0);
    mode = -1;
}

static void quad(int x, int y, int w, int h, u32 top, u32 bot)
{
    if (w <= 0 || h <= 0) return;
    set_mode(0);
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    GX_Position2s16(x, y);
    GX_Color1u32(top);
    GX_Position2s16(x + w, y);
    GX_Color1u32(top);
    GX_Position2s16(x + w, y + h);
    GX_Color1u32(bot);
    GX_Position2s16(x, y + h);
    GX_Color1u32(bot);
    GX_End();
}

static void tri(int x1, int y1, int x2, int y2, int x3, int y3, u32 c)
{
    set_mode(0);
    GX_Begin(GX_TRIANGLES, GX_VTXFMT0, 3);
    GX_Position2s16(x1, y1);
    GX_Color1u32(c);
    GX_Position2s16(x2, y2);
    GX_Color1u32(c);
    GX_Position2s16(x3, y3);
    GX_Color1u32(c);
    GX_End();
}

void ui_fill(int x, int y, int w, int h, int r, int g, int b)
{
    quad(x, y, w, h, RGBA(r, g, b, 255), RGBA(r, g, b, 255));
}

static void outline(int x, int y, int w, int h, u32 c)
{
    quad(x, y, w, 1, c, c);
    quad(x, y + h - 1, w, 1, c, c);
    quad(x, y, 1, h, c, c);
    quad(x + w - 1, y, 1, h, c, c);
}

void ui_box(int x, int y, int w, int h, int r, int g, int b)
{
    outline(x, y, w, h, RGBA(r, g, b, 255));
}

/* ---------------------------------------------------------------- text */

/* The system font's glyph atlas from libwiiosk (4-bit, anti-aliased), as an I4 texture. */
static void font_init(void)
{
    unsigned w = osk_font_atlas_w, h = osk_font_atlas_h;
    u8 *atlas = osk_font_unpack(), *buf = memalign(32, w * h / 2), *out = buf;
    if (!atlas || !buf) {
        free(atlas);
        free(buf);
        return;
    }
    for (unsigned ty = 0; ty < h; ty += 8) /* I4 tiles are 8x8 texels, 4 bytes a row */
        for (unsigned tx = 0; tx < w; tx += 8)
            for (unsigned y = 0; y < 8; y++, out += 4)
                memcpy(out, &atlas[((ty + y) * w + tx) / 2], 4);
    free(atlas);
    DCFlushRange(buf, w * h / 2);
    GX_InitTexObj(&fonttex, buf, w, h, GX_TF_I4, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjFilterMode(&fonttex, GX_LINEAR, GX_LINEAR);
}

/* Atlas units to pixels for a text size (about the height of a capital's line box). */
static float font_k(int size)
{
    return 23.0f * (size * 9 / 8.0f) / 36.0f / osk_font_cap;
}

/* Draws (or measures) UTF-8 s with its top-left at x, y; pitch > 0 centres every glyph in a fixed cell. Returns the
 * width. */
static int text_run(int x, int y, int size, u32 color, const char *s, int pitch, bool draw)
{
    float k = font_k(size), pen = x, base = y + size * 0.86f, aw = osk_font_atlas_w, ah = osk_font_atlas_h;
    if (draw) set_mode(1);
    uint32_t cp;
    size_t n;
    while ((n = OSK_UTF8Decode(s, &cp)) != 0) {
        s += n;
        if (cp < 0x20) continue;
        const osk_glyph *g = osk_find_glyph(cp);
        if (!g) g = osk_find_glyph('?');
        float adv = g->adv16 / 16.0f * k, gx = pitch ? pen + (pitch - adv) / 2 : pen;
        if (draw && g->w && g->h) {
            float x0 = gx + g->left * k, y0 = base - g->top * k, x1 = x0 + g->w * k, y1 = y0 + g->h * k;
            float s0 = g->x / aw, t0 = g->y / ah, s1 = (g->x + g->w) / aw, t1 = (g->y + g->h) / ah;
            GX_Begin(GX_QUADS, GX_VTXFMT1, 4);
            GX_Position2f32(x0, y0);
            GX_Color1u32(color);
            GX_TexCoord2f32(s0, t0);
            GX_Position2f32(x1, y0);
            GX_Color1u32(color);
            GX_TexCoord2f32(s1, t0);
            GX_Position2f32(x1, y1);
            GX_Color1u32(color);
            GX_TexCoord2f32(s1, t1);
            GX_Position2f32(x0, y1);
            GX_Color1u32(color);
            GX_TexCoord2f32(s0, t1);
            GX_End();
        }
        pen += pitch ? pitch : adv;
    }
    return (int)(pen - x + 0.5f);
}

int ui_text_w(const char *text, int size)
{
    return text_run(0, 0, size, 0, text, 0, false);
}

void ui_label(int x, int y, int size, uint32_t rgba, const char *fmt, ...)
{
    char b[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    text_run(x, y, size, rgba, b, 0, true);
}

static int mono_pitch(int size)
{
    return size * 53 / 100 + 1;
}

void ui_label_mono(int x, int y, int size, uint32_t rgba, const char *text)
{
    text_run(x, y, size, rgba, text, mono_pitch(size), true);
}

void ui_ascii(char *dst, size_t n, const char *s)
{
    size_t o = 0;
    for (const uint8_t *p = (const uint8_t *)s; *p && o + 1 < n; p++) {
        if (*p < 0x80)
            dst[o++] = (*p >= 0x20 || *p == '\n') ? *p : '?';
        else if (*p >= 0xC0)
            dst[o++] = '?'; /* one '?' per character, not per byte */
    }
    dst[o] = 0;
}

/* Word-wrapped text in a box; returns the y below the last line. */
static int wrap_text(int x, int y, int w, int size, u32 color, const char *text, int max_y)
{
    char line[256];
    int lh = size + size / 3;
    for (const char *p = text; *p && y + lh <= max_y;) {
        int n = 0, last_space = -1;
        while (p[n] && p[n] != '\n' && n < (int)sizeof line - 1) {
            if (p[n] == ' ') last_space = n;
            memcpy(line, p, n + 1);
            line[n + 1] = 0;
            if (ui_text_w(line, size) > w) {
                if (last_space > 0)
                    n = last_space;
                else if (n > 0)
                    n--;
                break;
            }
            n++;
        }
        memcpy(line, p, n);
        line[n] = 0;
        text_run(x, y, size, color, line, 0, true);
        y += lh;
        p += n;
        if (*p == ' ' || *p == '\n') p++;
    }
    return y;
}

/* ---------------------------------------------------------------- input */

static u32 read_buttons(void)
{
    INPUT_Update();
    u32 b = INPUT_ButtonsHeld(), out = 0; /* controllers, plus the keyboard and mouse mapped onto them */
    if (b & WPAD_BUTTON_A) out |= UI_A;
    if (b & WPAD_BUTTON_B) out |= UI_B;
    if (b & WPAD_BUTTON_PLUS) out |= UI_PLUS;
    if (b & WPAD_BUTTON_MINUS) out |= UI_MINUS;
    if (b & WPAD_BUTTON_1) out |= UI_ONE;
    if (b & WPAD_BUTTON_2) out |= UI_TWO;
    if (b & WPAD_BUTTON_HOME) out |= UI_HOME;
    if (INPUT_CursorMoved()) ptr_mode = saw_ptr = true;
    u32 up = WPAD_BUTTON_UP, dn = WPAD_BUTTON_DOWN, lf = WPAD_BUTTON_LEFT, rt = WPAD_BUTTON_RIGHT;
    /* a Wii Remote that was never pointed is held sideways: its "up" points screen-left */
    if (!saw_ptr && !strcmp(INPUT_Source(), "Wiimote")) {
        if (b & up) out |= UI_LEFT;
        if (b & lf) out |= UI_DOWN;
        if (b & dn) out |= UI_RIGHT;
        if (b & rt) out |= UI_UP;
    } else {
        if (b & up) out |= UI_UP;
        if (b & dn) out |= UI_DOWN;
        if (b & lf) out |= UI_LEFT;
        if (b & rt) out |= UI_RIGHT;
    }
    return out;
}

bool ui_pointer(int *x, int *y)
{
    int px, py;
    if (!ptr_mode || !INPUT_CursorActive()) return false;
    INPUT_CursorPosition(&px, &py);
    if (x) *x = px;
    if (y) *y = py;
    return true;
}

bool ui_pointer_in(int x, int y, int w, int h)
{
    int px, py;
    return ui_pointer(&px, &py) && px >= x && px < x + w && py >= y && py < y + h;
}

bool ui_pointer_down(void)
{
    return ui_pointer(NULL, NULL) && (held_now & UI_A);
}

/* ---------------------------------------------------------------- frames */

void ui_restore_gx(void)
{
    gx_state();
}

u32 ui_begin(void)
{
    held_now = read_buttons();
    u32 pressed = held_now & ~prev_held;
    u32 dirs = held_now & UI_ANY_DIR;
    if (dirs && dirs == (prev_held & UI_ANY_DIR)) {
        repeat_frames++;
        if (repeat_frames >= 18 && (repeat_frames - 18) % 3 == 0) pressed |= dirs;
    } else
        repeat_frames = 0;
    prev_held = held_now;
    if (pressed & UI_ANY_DIR) ptr_mode = false;
    frame_k = pressed;
    gx_state();
    quad(0, 0, sw, sh, RGBA(22, 28, 52, 255), RGBA(8, 10, 22, 255));
    return pressed;
}

void ui_end(void)
{
    int x, y;
    if (INPUT_CursorActive()) { /* the pointer: a white arrow with a dark edge */
        INPUT_CursorPosition(&x, &y);
        tri(x - 1, y - 2, x - 1, y + 25, x + 18, y + 18, RGBA(10, 10, 20, 255));
        tri(x + 1, y + 2, x + 1, y + 20, x + 13, y + 15, RGBA(255, 255, 255, 255));
    }
    GX_DrawDone();
    GX_CopyDisp(xfbs[fb], GX_TRUE);
    GX_Flush();
    VIDEO_SetNextFramebuffer(xfbs[fb]);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    fb ^= 1;
}

void ui_init(void)
{
    VIDEO_Init();
    INPUT_Init(); /* libwiiinput: Wii Remote (+ Nunchuk), Classic, GC pad, USB keyboard and mouse */
    rmode = VIDEO_GetPreferredMode(NULL);
    xfbs[0] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
    xfbs[1] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
    VIDEO_Configure(rmode);
    VIDEO_ClearFrameBuffer(rmode, xfbs[0], COLOR_BLACK);
    VIDEO_ClearFrameBuffer(rmode, xfbs[1], COLOR_BLACK);
    VIDEO_SetNextFramebuffer(xfbs[0]);
    VIDEO_SetBlack(false);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (rmode->viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();
    sw = rmode->fbWidth;
    sh = rmode->efbHeight;
    void *fifo = MEM_K0_TO_K1(memalign(32, FIFO_SIZE));
    memset(fifo, 0, FIFO_SIZE);
    GX_Init(fifo, FIFO_SIZE);
    GX_SetCopyClear((GXColor){0, 0, 0, 255}, GX_MAX_Z24);
    font_init();
    INPUT_SetScreenSize(sw, sh);
    gx_state();
}

void ui_shutdown(void)
{
    INPUT_Shutdown();
}

/* ---------------------------------------------------------------- page and buttons */

typedef struct {
    u32 bit;
    char key[8];
    char label[40];
} chip_t;

static u32 key_bit(const char *k, int n)
{
    if (n == 1) switch (k[0]) {
        case 'A':
            return UI_A;
        case 'B':
            return UI_B;
        case '1':
            return UI_ONE;
        case '2':
            return UI_TWO;
        case '+':
            return UI_PLUS;
        case '-':
            return UI_MINUS;
        }
    if (n == 4 && !strncmp(k, "HOME", 4)) return UI_HOME;
    return 0;
}

/* "A: Select  B: Back  1: Rename" or "A:Paint 1/2:Colour": a key, a colon, then its label up to the next key */
static int parse_hint(const char *h, chip_t *c, int max)
{
    int n = 0;
    const char *p = h;
    while (*p && n < max) {
        while (*p == ' ')
            p++;
        const char *q = p;
        while (*q && *q != ':' && *q != ' ')
            q++;
        if (*q != ':') {
            while (*p && *p != ' ')
                p++;
            continue;
        }
        int kl = q - p;
        if (kl > 7) kl = 7;
        memcpy(c[n].key, p, kl);
        c[n].key[kl] = 0;
        c[n].bit = key_bit(p, kl);
        q++;
        while (*q == ' ')
            q++;
        const char *e = q;
        for (const char *r = q; *r;) {
            while (*r == ' ')
                r++;
            const char *w = r;
            while (*r && *r != ' ')
                r++;
            const char *colon = memchr(w, ':', r - w);
            if (colon && colon - w <= 7) break; /* the next key */
            e = r;
        }
        int ll = e - q;
        if (ll > 39) ll = 39;
        memcpy(c[n].label, q, ll);
        c[n].label[ll] = 0;
        n++;
        p = e;
    }
    return n;
}

static int foot_reserve; /* pixels kept clear on the right of the footer (for a list's counter) */

u32 ui_page(const char *title, const char *hint)
{
    u32 got = 0;
    quad(0, 0, sw, TITLE_H, RGBA(46, 88, 168, 255), RGBA(26, 52, 110, 255));
    quad(0, TITLE_H, sw, 2, RGBA(255, 216, 96, 255), RGBA(255, 176, 40, 255));
    text_run(16 + 1, 9 + 1, 24, RGBA(0, 0, 20, 160), title, 0, true);
    text_run(16, 9, 24, C_TEXT, title, 0, true);
    quad(0, sh - FOOT_H, sw, FOOT_H, RGBA(24, 30, 58, 255), RGBA(14, 18, 38, 255));
    quad(0, sh - FOOT_H, sw, 1, RGBA(70, 84, 130, 255), RGBA(70, 84, 130, 255));
    chip_t chips[8];
    int n = hint ? parse_hint(hint, chips, 8) : 0, x = 10, y = sh - FOOT_H + 6;
    for (int i = 0; i < n; i++) {
        int kw = ui_text_w(chips[i].key, 15) + 12, lw = ui_text_w(chips[i].label, 15), w = kw + lw + 14;
        if (x + w > sw - 6 - foot_reserve) break; /* leave room for a right-aligned counter (lists) */
        bool hot = chips[i].bit && ui_pointer_in(x, y, w, 26);
        quad(x, y, w, 26, hot ? RGBA(70, 110, 190, 255) : RGBA(40, 50, 88, 255),
             hot ? RGBA(50, 84, 150, 255) : RGBA(30, 38, 70, 255));
        quad(x, y, kw, 26, RGBA(255, 216, 96, 255), RGBA(230, 170, 50, 255));
        text_run(x + 6, y + 5, 15, RGBA(30, 24, 0, 255), chips[i].key, 0, true);
        text_run(x + kw + 7, y + 5, 15, C_TEXT, chips[i].label, 0, true);
        if (hot && (frame_k & UI_A)) got |= chips[i].bit;
        x += w + 8;
    }
    return got;
}

static bool hit(int x, int y, int w, int h)
{
    return ui_pointer_in(x, y, w, h) && (frame_k & UI_A);
}

bool ui_button(int x, int y, int w, int h, const char *label)
{
    bool hot = ui_pointer_in(x, y, w, h);
    quad(x, y, w, h, hot ? RGBA(84, 128, 214, 255) : RGBA(52, 78, 140, 255),
         hot ? RGBA(54, 90, 170, 255) : RGBA(32, 50, 100, 255));
    outline(x, y, w, h, hot ? RGBA(255, 216, 96, 255) : RGBA(110, 130, 190, 255));
    int tw = ui_text_w(label, 18);
    text_run(x + (w - tw) / 2, y + (h - 18) / 2, 18, C_TEXT, label, 0, true);
    return hit(x, y, w, h);
}

bool ui_arrow(int x, int y, int w, int h, bool up)
{
    bool hot = ui_pointer_in(x, y, w, h);
    quad(x, y, w, h, hot ? RGBA(84, 128, 214, 255) : RGBA(52, 78, 140, 255),
         hot ? RGBA(54, 90, 170, 255) : RGBA(32, 50, 100, 255));
    outline(x, y, w, h, hot ? RGBA(255, 216, 96, 255) : RGBA(110, 130, 190, 255));
    int cx = x + w / 2, cy = y + h / 2, s = h / 4 + 2;
    if (up)
        tri(cx - s, cy + s / 2, cx + s, cy + s / 2, cx, cy - s, C_TEXT);
    else
        tri(cx - s, cy - s / 2, cx, cy + s, cx + s, cy - s / 2, C_TEXT);
    return hit(x, y, w, h);
}

/* ---------------------------------------------------------------- dialogs */

static u32 dialog(const char *title, const char *text, const char *hint)
{
    u32 chips = ui_page(title, hint);
    int x = 40, y = 70, w = sw - 80, h = sh - 70 - FOOT_H - 24;
    quad(x + 4, y + 4, w, h, RGBA(0, 0, 0, 110), RGBA(0, 0, 0, 110));
    quad(x, y, w, h, RGBA(40, 50, 90, 255), RGBA(28, 36, 68, 255));
    outline(x, y, w, h, RGBA(90, 108, 170, 255));
    wrap_text(x + 20, y + 18, w - 40, 20, C_TEXT, text, y + h - 8);
    return chips;
}

void ui_message(const char *title, const char *text)
{
    for (;;) {
        u32 k = ui_begin();
        u32 chip = dialog(title, text, "A: OK");
        ui_end();
        if ((k | chip) & (UI_A | UI_B | UI_HOME)) return;
    }
}

bool ui_confirm(const char *title, const char *text)
{
    for (;;) {
        u32 k = ui_begin();
        u32 chip = dialog(title, text, "A: Yes  B: No");
        ui_end();
        k |= chip;
        if (k & UI_A) return true;
        if (k & (UI_B | UI_HOME)) return false;
    }
}

void ui_busy(const char *text)
{
    ui_begin();
    dialog("Please wait", text, "");
    ui_end();
}

/* ---------------------------------------------------------------- lists */

static int hold_step(int x, int y, int w, int h, int *hold) /* a held pointer click that repeats; true on each step */
{
    if (ui_pointer_in(x, y, w, h) && (held_now & UI_A)) {
        (*hold)++;
        return *hold == 1 || (*hold > 14 && *hold % 3 == 0);
    }
    return 0;
}

static int list_core(const char *title, int count, ui_row_fn row, void *ctx, int cur, const char *hint, u32 extra,
                     u32 *key, bool big)
{
    const int size = big ? 21 : 17, rowh = big ? 32 : 25, x0 = 16, y0 = TITLE_H + 12, sbw = 18;
    int per = (sh - FOOT_H - y0 - 8) / rowh;
    int w = sw - 2 * x0 - sbw - 6;
    if (cur < 0 || cur >= count) cur = 0;
    int top = cur - per / 2, hold_up = 0, hold_dn = 0;
    char buf[200];
    if (key) *key = 0;
    for (;;) {
        u32 k = ui_begin(), phys = k;
        if (top > count - per) top = count - per;
        if (top < 0) top = 0;
        if (cur < top) top = cur;
        if (cur >= top + per) top = cur - per + 1;
        int px = 0, py = 0, hover = -1;
        if (ui_pointer(&px, &py) && px >= x0 && px < x0 + w && py >= y0 && py < y0 + per * rowh) {
            hover = top + (py - y0) / rowh;
            if (hover >= count) hover = -1;
        }
        char foot[200];
        snprintf(foot, sizeof foot, "%s", hint ? hint : "A: Select  B: Back");
        char cnt[32];
        snprintf(cnt, sizeof cnt, "%d / %d", count ? cur + 1 : 0, count);
        foot_reserve = ui_text_w(cnt, 15) + 24; /* so footer chips don't run under the counter */
        u32 chips = ui_page(title, foot);
        foot_reserve = 0;
        k |= chips;
        text_run(sw - 14 - ui_text_w(cnt, 15), sh - FOOT_H + 11, 15, C_DIM, cnt, 0, true);
        if (hover >= 0) cur = hover;
        quad(x0 - 2, y0 - 4, w + 4, per * rowh + 8, RGBA(14, 18, 36, 255), RGBA(14, 18, 36, 255));
        GX_SetScissor(x0, y0, w, per * rowh);
        for (int i = top; i < top + per && i < count; i++) {
            int y = y0 + (i - top) * rowh;
            buf[0] = 0;
            row(i, buf, sizeof buf, ctx);
            if (i == cur) {
                quad(x0, y, w, rowh, RGBA(70, 124, 220, 255), RGBA(44, 86, 170, 255));
                quad(x0, y, 4, rowh, RGBA(255, 216, 96, 255), RGBA(255, 176, 40, 255));
            } else
                quad(x0, y, w, rowh, (i & 1) ? RGBA(26, 32, 58, 255) : RGBA(31, 38, 68, 255),
                     (i & 1) ? RGBA(26, 32, 58, 255) : RGBA(31, 38, 68, 255));
            text_run(x0 + 12, y + (rowh - size) / 2, size, i == cur ? RGBA(255, 255, 255, 255) : C_TEXT, buf,
                     big ? 0 : mono_pitch(size), true);
        }
        if (!count) text_run(x0 + 12, y0 + 6, 18, C_DIM, "(nothing here)", 0, true);
        GX_SetScissor(0, 0, sw, sh);
        mode = -1;
        /* scroll bar: arrows at the ends, a thumb, and a track that pages */
        int sx = sw - x0 - sbw, th = per * rowh - 2 * 24;
        if (ui_arrow(sx, y0, sbw, 22, true) || hold_step(sx, y0, sbw, 22, &hold_up) > 0) top -= 3;
        if (ui_arrow(sx, y0 + per * rowh - 22, sbw, 22, false) ||
            hold_step(sx, y0 + per * rowh - 22, sbw, 22, &hold_dn) > 0)
            top += 3;
        if (!(held_now & UI_A)) hold_up = hold_dn = 0;
        quad(sx, y0 + 24, sbw, th, RGBA(30, 38, 70, 255), RGBA(30, 38, 70, 255));
        if (count > per) {
            int thumb = th * per / count, ty = y0 + 24 + (th - thumb) * top / (count - per);
            if (thumb < 16) thumb = 16;
            quad(sx + 2, ty, sbw - 4, thumb, RGBA(120, 150, 220, 255), RGBA(80, 108, 180, 255));
            if (hit(sx, y0 + 24, sbw, th)) top += py < ty ? -per : per;
        }
        ui_end();
        if (top < 0) top = 0;
        if (count > per && top > count - per) top = count - per;
        if (k & UI_UP)
            cur = cur > 0 ? cur - 1 : count - 1;
        else if (k & UI_DOWN)
            cur = cur + 1 < count ? cur + 1 : 0;
        else if (k & UI_LEFT)
            cur = cur - per > 0 ? cur - per : 0;
        else if (k & UI_RIGHT)
            cur = cur + per < count ? cur + per : count - 1;
        else if (k & UI_A) {
            bool chosen = (chips & UI_A) || (hover >= 0 && (phys & UI_A)) || (!ui_pointer(NULL, NULL) && (phys & UI_A));
            if (count && chosen) return cur;
        } else if ((k & UI_B) || ((k & UI_HOME) && !(extra & UI_HOME)))
            return -1;
        else if (k & extra) {
            if (key) *key = k & extra;
            return count ? cur : 0;
        }
        if (cur < 0) cur = 0;
    }
}

/* Search: any list longer than a screen filters on the text of its rows (names, codes, whatever the row shows).
 * HOME (or its footer chip) asks for the text; B clears a search before it leaves the list. Callers get the index of
 * the row in the whole list, so none of them knows a search happened. */
typedef struct {
    ui_row_fn row;
    void *ctx;
    const int *map;
} filt_t;
static void filt_row(int i, char *out, size_t n, void *ctx)
{
    const filt_t *f = ctx;
    f->row(f->map[i], out, n, f->ctx);
}

static bool has_text(const char *hay, const char *q)
{
    for (; *hay; hay++) {
        size_t i = 0;
        while (q[i] && hay[i] && tolower((unsigned char)hay[i]) == tolower((unsigned char)q[i]))
            i++;
        if (!q[i]) return true;
    }
    return !*q;
}

static int list_impl(const char *title, int count, ui_row_fn row, void *ctx, int cur, const char *hint, u32 extra,
                     u32 *key, bool big)
{
    const int rowh = big ? 32 : 25, per = (sh - FOOT_H - (TITLE_H + 12) - 8) / rowh;
    if (count <= per || (extra & UI_HOME)) return list_core(title, count, row, ctx, cur, hint, extra, key, big);
    int *map = malloc((size_t)count * sizeof *map);
    if (!map) return list_core(title, count, row, ctx, cur, hint, extra, key, big);
    for (int i = 0; i < count; i++)
        map[i] = i;
    int n = count, ret = -1;
    char q[32] = "", t[160], h[220], buf[200];
    filt_t f = {row, ctx, map};
    if (key) *key = 0;
    for (;;) {
        int fc = 0;
        for (int i = 0; i < n; i++)
            if (map[i] == cur) {
                fc = i;
                break;
            }
        if (q[0])
            snprintf(t, sizeof t, "%s  [\"%s\": %d]", title, q, n);
        else
            snprintf(t, sizeof t, "%s", title);
        snprintf(h, sizeof h, "%s  HOME: Search%s", hint ? hint : "A: Select  B: Back", q[0] ? "  B: All" : "");
        u32 k2 = 0;
        int r = list_core(t, n, filt_row, &f, fc, h, extra | UI_HOME, &k2, big);
        if (k2 & UI_HOME) {
            if (n) cur = map[r];
            if (!ui_text("Search this list", q, sizeof q - 1)) continue;
            n = 0;
            for (int i = 0; i < count; i++) {
                buf[0] = 0;
                row(i, buf, sizeof buf, ctx);
                if (has_text(buf, q)) map[n++] = i;
            }
            if (!n) {
                ui_message("Search", "Nothing in this list matches.");
                q[0] = 0;
                for (int i = 0; i < count; i++)
                    map[i] = i;
                n = count;
            }
            continue;
        }
        if (r < 0) {
            if (!q[0]) break;
            q[0] = 0; /* B: back to the whole list first */
            for (int i = 0; i < count; i++)
                map[i] = i;
            n = count;
            continue;
        }
        if (!n) continue;
        if (key) *key = k2;
        ret = map[r];
        break;
    }
    free(map);
    return ret;
}

int ui_list(const char *title, int count, ui_row_fn row, void *ctx, int cur, const char *hint, u32 extra, u32 *key)
{
    return list_impl(title, count, row, ctx, cur, hint, extra, key, false);
}

static void menu_row(int i, char *out, size_t n, void *ctx)
{
    snprintf(out, n, "%s", ((const char *const *)ctx)[i]);
}

int ui_menu(const char *title, const char *const *items, int count, int start)
{
    return list_impl(title, count, menu_row, (void *)items, start, "A: Select  B: Back", 0, NULL, true);
}

bool ui_choice(const char *title, const char *const *names, int count, int *val)
{
    int r = list_impl(title, count, menu_row, (void *)names, *val, "A: Choose  B: Cancel", 0, NULL, true);
    if (r < 0) return false;
    *val = r;
    return true;
}

/* ---------------------------------------------------------------- number and hex entry */

/* Type a value on the Wii's on-screen keyboard (libwiiosk numeric keypad: digits and a leading '-').
 * Returns true and the clamped value when the user confirms a parseable number. */
static bool number_osk(const char *title, int64_t cur, int64_t min, int64_t max, int64_t *out)
{
    char init[24], buf[24];
    snprintf(init, sizeof init, "%lld", (long long)cur);
    osk_config cfg;
    OSK_DefaultConfig(&cfg);
    cfg.title = title;
    cfg.initial = init;
    cfg.max_chars = 20;
    cfg.layout = OSK_LAYOUT_NUMPAD; /* locked keypad: 0-9, '-', '.', ',' */
    cfg.screen_width = sw;
    cfg.screen_height = sh;
    cfg.flags |= OSK_FLAG_LOCK_LAYOUT | OSK_FLAG_NO_DICTIONARY | OSK_FLAG_GX_READY;
    bool done = OSK_Prompt(&cfg, rmode, xfbs[fb ^ 1], buf, sizeof buf) == OSK_STATUS_DONE;
    gx_state();
    prev_held = read_buttons();
    if (!done) return false;
    char *end;
    long long v = strtoll(buf, &end, 10);
    if (end == buf) return false; /* nothing numeric was typed */
    if (v < min) v = min;
    if (v > max) v = max;
    *out = v;
    return true;
}

bool ui_number(const char *title, const char *label, int64_t *val, int64_t min, int64_t max)
{
    int64_t v = *val;
    static const int d1[4] = {-1000, -100, -10, -1}, d2[4] = {1, 10, 100, 1000};
    for (;;) {
        u32 k = ui_begin();
        k |= ui_page(title, "A: OK  B: Cancel  1: Max  2: Min  (tap the value to type)");
        int cx = sw / 2;
        int lw = ui_text_w(label, 20);
        text_run(cx - lw / 2, 62, 20, C_TEXT, label, 0, true);
        char t[40];
        snprintf(t, sizeof t, "%lld", (long long)v);
        quad(cx - 150, 96, 300, 62, RGBA(14, 18, 36, 255), RGBA(14, 18, 36, 255));
        outline(cx - 150, 96, 300, 62, RGBA(90, 108, 170, 255));
        text_run(cx - ui_text_w(t, 40) / 2, 106, 40, C_ACCENT, t, 0, true);
        bool type_box = hit(cx - 150, 96, 300, 62); /* tapping the value opens the keyboard */
        snprintf(t, sizeof t, "Range %lld .. %lld", (long long)min, (long long)max);
        text_run(cx - ui_text_w(t, 15) / 2, 166, 15, C_DIM, t, 0, true);
        char b[16];
        for (int i = 0; i < 4; i++) {
            snprintf(b, sizeof b, "%+d", d1[i]);
            if (ui_button(cx - 190 + i * 98, 204, 88, 46, b)) v += d1[i];
            snprintf(b, sizeof b, "%+d", d2[i]);
            if (ui_button(cx - 190 + i * 98, 258, 88, 46, b)) v += d2[i];
        }
        if (ui_button(cx - 190, 316, 118, 46, "Min")) v = min;
        bool type_btn = ui_button(cx - 66, 316, 132, 46, "Type");
        if (ui_button(cx + 72, 316, 118, 46, "Max")) v = max;
        bool ok = ui_button(cx - 190, 376, 184, 40, "OK"), cancel = ui_button(cx + 6, 376, 184, 40, "Cancel");
        ui_end();
        if (type_btn || type_box) {
            int64_t typed;
            if (number_osk(title, v, min, max, &typed)) v = typed;
            continue;
        }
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
        if (ok || ((k & UI_A) && !ui_pointer(NULL, NULL))) {
            *val = v;
            return true;
        }
        if (cancel || (k & (UI_B | UI_HOME))) return false;
    }
}

bool ui_hex(const char *title, const char *label, uint32_t *val, int digits)
{
    uint32_t v = *val;
    int pos = 0;
    for (;;) {
        u32 k = ui_begin();
        k |= ui_page(title, "A: OK  B: Cancel  +: +0x100  -: -0x100");
        int cx = sw / 2, bw = 46, gap = 6, total = digits * (bw + gap) - gap, x = cx - total / 2;
        text_run(cx - ui_text_w(label, 20) / 2, 62, 20, C_TEXT, label, 0, true);
        int step = 0, sel = pos;
        for (int i = 0; i < digits; i++) {
            int bx = x + i * (bw + gap), sh_ = (digits - 1 - i) * 4;
            if (ui_arrow(bx, 110, bw, 34, true)) {
                step = 1;
                sel = i;
            }
            quad(bx, 150, bw, 64, i == pos ? RGBA(70, 124, 220, 255) : RGBA(14, 18, 36, 255),
                 i == pos ? RGBA(44, 86, 170, 255) : RGBA(14, 18, 36, 255));
            outline(bx, 150, bw, 64, RGBA(90, 108, 170, 255));
            char c[2] = {"0123456789ABCDEF"[(v >> sh_) & 0xF], 0};
            text_run(bx + (bw - ui_text_w(c, 40)) / 2, 160, 40, C_ACCENT, c, 0, true);
            if (hit(bx, 150, bw, 64)) pos = i;
            if (ui_arrow(bx, 220, bw, 34, false)) {
                step = -1;
                sel = i;
            }
        }
        bool ok = ui_button(cx - 190, 300, 184, 44, "OK"), cancel = ui_button(cx + 6, 300, 184, 44, "Cancel");
        ui_end();
        if (step) {
            int s = (digits - 1 - sel) * 4;
            v = (v & ~(0xFu << s)) | ((((v >> s) + step) & 0xF) << s);
            pos = sel;
        }
        int s = (digits - 1 - pos) * 4;
        if (k & UI_LEFT) pos = pos > 0 ? pos - 1 : digits - 1;
        if (k & UI_RIGHT) pos = pos + 1 < digits ? pos + 1 : 0;
        if (k & UI_UP) v = (v & ~(0xFu << s)) | ((((v >> s) + 1) & 0xF) << s);
        if (k & UI_DOWN) v = (v & ~(0xFu << s)) | ((((v >> s) - 1) & 0xF) << s);
        if (k & UI_PLUS) v += 0x100;
        if (k & UI_MINUS) v -= 0x100;
        if (digits < 8) v &= (1u << (digits * 4)) - 1;
        if (ok || ((k & UI_A) && !ui_pointer(NULL, NULL))) {
            *val = v;
            return true;
        }
        if (cancel || (k & (UI_B | UI_HOME))) return false;
    }
}

/* ---------------------------------------------------------------- text entry */

bool ui_text(const char *title, char *buf, int maxchars)
{
    /* libwiiosk: the Wii system keyboard. buf is ASCII only (callers' buffers), so a result with other characters
     * is sent back to the keyboard. */
    char init[96], out[256];
    ui_ascii(init, sizeof init, buf);
    for (;;) {
        osk_config cfg;
        OSK_DefaultConfig(&cfg);
        cfg.title = title;
        cfg.initial = init;
        cfg.max_chars = maxchars;
        cfg.screen_width = sw;
        cfg.screen_height = sh;
        cfg.flags |= OSK_FLAG_NO_DICTIONARY | OSK_FLAG_GX_READY;
        bool done = OSK_Prompt(&cfg, rmode, xfbs[fb ^ 1], out, sizeof out) == OSK_STATUS_DONE;
        gx_state();
        prev_held = read_buttons();
        if (!done) return false;
        bool ascii = true;
        for (const char *p = out; *p; p++)
            if ((uint8_t)*p >= 0x80) ascii = false;
        if (ascii) {
            strcpy(buf, out);
            return true;
        }
        ui_message("Name", "Only plain English letters, digits and punctuation can be typed here.");
        ui_ascii(init, sizeof init, out);
    }
}

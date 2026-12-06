#ifndef UI_H
#define UI_H
/* Console UI for the Wii: text screens on the libogc console, a few pixel rectangles drawn into the same
 * framebuffer (town map, pattern editor), and Wii Remote / Classic Controller / GameCube pad input folded into
 * one set of buttons. */
#include <gccore.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    UI_A = 1 << 0, UI_B = 1 << 1, UI_UP = 1 << 2, UI_DOWN = 1 << 3, UI_LEFT = 1 << 4, UI_RIGHT = 1 << 5,
    UI_PLUS = 1 << 6, UI_MINUS = 1 << 7, UI_ONE = 1 << 8, UI_TWO = 1 << 9, UI_HOME = 1 << 10,
};
#define UI_ANY_DIR (UI_UP | UI_DOWN | UI_LEFT | UI_RIGHT)

void ui_init(void);
int ui_cols(void);
int ui_rows(void);
void ui_shutdown(void);

/* input: ui_wait blocks for a press (D-pad auto-repeats); ui_poll waits one frame and returns presses (0: none) */
u32 ui_wait(void);
u32 ui_poll(void);
u32 ui_held(void);

/* text. Everything goes through ui_put, which turns non-ASCII characters into '?' (the console font is ASCII). */
void ui_clear(void);
void ui_at(int row, int col);
void ui_put(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void ui_color(int fg, bool bold);   /* 0 black .. 7 white */
void ui_reverse(bool on);
void ui_reset(void);
void ui_header(const char *title);
void ui_footer(const char *hint);
void ui_ascii(char *dst, size_t n, const char *utf8);

/* pixels, in framebuffer coordinates (640 x 480 or so); x and w are rounded to even */
void ui_rect(int x, int y, int w, int h, int r, int g, int b);
int ui_px_x(int col);               /* left edge of a text column */
int ui_px_y(int row);
int ui_screen_w(void);
int ui_screen_h(void);

/* widgets; every one blocks and leaves the screen for the caller to redraw */
void ui_message(const char *title, const char *text);
bool ui_confirm(const char *title, const char *text);
void ui_busy(const char *text);
typedef void (*ui_row_fn)(int i, char *out, size_t n, void *ctx);
/* A scrolling list. Returns the chosen index (A), -1 (B). Keys in `extra` end the list too: the cursor row is
 * returned and *key says which. */
int ui_list(const char *title, int count, ui_row_fn row, void *ctx, int start, const char *hint, u32 extra, u32 *key);
int ui_menu(const char *title, const char *const *items, int count, int start);
bool ui_number(const char *title, const char *label, int64_t *val, int64_t min, int64_t max);
bool ui_hex(const char *title, const char *label, uint32_t *val, int digits);
bool ui_text(const char *title, char *buf, int maxchars);
bool ui_choice(const char *title, const char *const *names, int count, int *val);

#endif

#ifndef UI_H
#define UI_H
/* GUI for the Wii: GX 2D drawing with the console's own font, a pointer (Wii Remote IR or USB mouse) and buttons.
 * Every screen is a loop of ui_begin() ... ui_end(): input is read and the page is cleared in ui_begin, the cursor
 * is drawn and the frame shown in ui_end. The widgets below (lists, dialogs, number and text entry) are loops of
 * that kind; the pixel editors build their own with the drawing calls. */
#include <gccore.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    UI_A = 1 << 0,
    UI_B = 1 << 1,
    UI_UP = 1 << 2,
    UI_DOWN = 1 << 3,
    UI_LEFT = 1 << 4,
    UI_RIGHT = 1 << 5,
    UI_PLUS = 1 << 6,
    UI_MINUS = 1 << 7,
    UI_ONE = 1 << 8,
    UI_TWO = 1 << 9,
    UI_HOME = 1 << 10,
};
#define UI_ANY_DIR (UI_UP | UI_DOWN | UI_LEFT | UI_RIGHT)

void ui_init(void);
void ui_shutdown(void);
int ui_screen_w(void);
int ui_screen_h(void);

/* frames. ui_begin reads input and returns the buttons pressed this frame (D-pad auto-repeats); ui_held is what is
 * down now. ui_pointer says where the pointer is when the user is using it (not the D-pad) and fills x, y. */
u32 ui_begin(void);
void ui_end(void);
u32 ui_held(void);
/* sets the GX state the drawing calls need again, after something else (Dear ImGui) drew with its own */
void ui_restore_gx(void);
bool ui_pointer(int *x, int *y);
bool ui_pointer_in(int x, int y, int w, int h);
bool ui_pointer_down(void); /* the pointer is in use and A is held */

/* drawing, in screen pixels (about 640 x 480), y down */
void ui_fill(int x, int y, int w, int h, int r, int g, int b);
void ui_box(int x, int y, int w, int h, int r, int g, int b); /* 1 pixel outline */
void ui_label(int x, int y, int size, uint32_t rgba, const char *fmt, ...) __attribute__((format(printf, 5, 6)));
void ui_label_mono(int x, int y, int size, uint32_t rgba, const char *text); /* fixed pitch, for columns */
int ui_text_w(const char *text, int size);
/* A title bar and a bar of clickable key chips built from hint ("A: Select  B: Back  1: Rename"). Returns the
 * buttons whose chip was clicked this frame (OR them into the frame's presses). */
u32 ui_page(const char *title, const char *hint);
/* A button; true when it was clicked this frame (A pressed while the pointer is on it). */
bool ui_button(int x, int y, int w, int h, const char *label);
bool ui_arrow(int x, int y, int w, int h, bool up);
void ui_ascii(char *dst, size_t n, const char *utf8);

/* widgets; every one blocks until the user answers */
void ui_message(const char *title, const char *text);
bool ui_confirm(const char *title, const char *text);
void ui_busy(const char *text);
typedef void (*ui_row_fn)(int i, char *out, size_t n, void *ctx);
/* A scrolling list. Returns the chosen index (A or a click), -1 (B). Keys in `extra` end the list too: the cursor row
 * is returned and *key says which. */
int ui_list(const char *title, int count, ui_row_fn row, void *ctx, int start, const char *hint, u32 extra, u32 *key);
int ui_menu(const char *title, const char *const *items, int count, int start);
bool ui_number(const char *title, const char *label, int64_t *val, int64_t min, int64_t max);
bool ui_hex(const char *title, const char *label, uint32_t *val, int digits);
bool ui_text(const char *title, char *buf, int maxchars);
bool ui_choice(const char *title, const char *const *names, int count, int *val);

#endif

#ifndef INSPECTOR_H
#define INSPECTOR_H
/* A hex view of a whole save, drawn with Dear ImGui (libs/imgui) under the app's own title bar and key chips. Bytes
 * that differ from the save as it was opened are highlighted; the cursor's place is named from `regions` (the smallest
 * one holding it) and read as u8 / u16 / u32 (big-endian). Edits go straight into buf. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *name;
    size_t off, len;
} insp_region_t;
/* optional: one more line about the cursor's place, such as the item a u16 there names */
typedef void (*insp_note_fn)(size_t off, char *out, size_t n, void *ctx);

/* orig may be NULL (or of another length): then nothing is highlighted. Returns true when a byte was changed. */
bool inspector_run(const char *title, uint8_t *buf, size_t len, const uint8_t *orig, size_t origlen,
                   const insp_region_t *regions, int nregions, insp_note_fn note, void *ctx);

#ifdef __cplusplus
}
#endif
#endif

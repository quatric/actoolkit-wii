#ifndef IMGLOAD_H
#define IMGLOAD_H
/* Decode a picture file to RGBA (top row first). Supports BMP, TGA, GIF (first frame), PNG, JPEG and WebP -
 * the common formats GodModeWii reads. The BMP/TGA/GIF decoders are GodModeWii's (bmp.c, tga.c, gif.c);
 * PNG/JPEG/WebP go through the devkitPro portlibs. */
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/* The picture at `path` as malloc'd RGBA, w*h*4 bytes, top row first. NULL if it isn't a picture this
 * understands, is larger than 4096x4096, or can't be read. Caller frees. */
uint8_t *img_load(const char *path, int *w, int *h);

/* Decode an already-read buffer the same way (does not take ownership of buf). */
uint8_t *img_decode(const uint8_t *buf, size_t len, int *w, int *h);

#endif

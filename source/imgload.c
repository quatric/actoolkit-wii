/* Picture loading for the pattern converter: BMP, TGA, GIF, PNG, JPEG, WebP -> RGBA (top row first).
 * The BMP/TGA/GIF decoders come from GodModeWii (bmp.c, tga.c, gif.c, GPL-3.0); PNG, JPEG and WebP use the
 * devkitPro portlibs (libpng, libjpeg-turbo, libwebp), decoded in memory the same way GodModeWii's image.c does.
 * Copyright (C) 2026 quatric. GPL-3.0-or-later, see LICENSE. */
#include "imgload.h"

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <png.h>
#include <jpeglib.h>
#include <webp/decode.h>

#include "bmp.h"
#include "tga.h"
#include "gif.h"

#define IMG_MAX 4096

/* ------------------------------------------------------------------ PNG */
typedef struct {
    const uint8_t *p;
    uint32_t left;
} pngsrc;
static void png_read_mem(png_structp png, png_bytep out, png_size_t n)
{
    pngsrc *r = png_get_io_ptr(png);
    if (n > r->left) png_error(png, "short");
    memcpy(out, r->p, n);
    r->p += n;
    r->left -= n;
}
static uint8_t *decode_png(const uint8_t *buf, size_t len, int *w, int *h)
{
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info = png ? png_create_info_struct(png) : NULL;
    uint8_t *volatile rgba = NULL;
    png_bytep *volatile rows = NULL;
    if (!info) goto out;
    if (setjmp(png_jmpbuf(png))) {
        free(rgba);
        rgba = NULL;
        goto out;
    }

    pngsrc r = {buf, (uint32_t)len};
    png_set_read_fn(png, &r, png_read_mem);
    png_read_info(png, info);
    png_uint_32 pw = png_get_image_width(png, info), ph = png_get_image_height(png, info);
    if (!pw || !ph || pw > IMG_MAX || ph > IMG_MAX) goto out;
    png_set_expand(png);
    png_set_strip_16(png);
    png_set_gray_to_rgb(png);
    png_set_add_alpha(png, 0xFF, PNG_FILLER_AFTER);
    png_set_interlace_handling(png);
    png_read_update_info(png, info);

    rgba = malloc((size_t)pw * ph * 4);
    rows = malloc((size_t)ph * sizeof(png_bytep));
    if (!rgba || !rows) {
        free(rgba);
        rgba = NULL;
        goto out;
    }
    for (png_uint_32 y = 0; y < ph; y++)
        rows[y] = rgba + (size_t)y * pw * 4;
    png_read_image(png, rows);
    *w = (int)pw;
    *h = (int)ph;
out:
    free(rows);
    png_destroy_read_struct(&png, info ? &info : NULL, NULL);
    return rgba;
}

/* ------------------------------------------------------------------ JPEG */
struct jerr {
    struct jpeg_error_mgr mgr;
    jmp_buf jb;
};
static void jpeg_fail(j_common_ptr c)
{
    longjmp(((struct jerr *)c->err)->jb, 1);
}
static uint8_t *decode_jpeg(const uint8_t *buf, size_t len, int *w, int *h)
{
    struct jpeg_decompress_struct cinfo;
    struct jerr err;
    uint8_t *volatile rgba = NULL;
    uint8_t *volatile row = NULL;
    cinfo.err = jpeg_std_error(&err.mgr);
    err.mgr.error_exit = jpeg_fail;
    if (setjmp(err.jb)) {
        jpeg_destroy_decompress(&cinfo);
        free(rgba);
        free(row);
        return NULL;
    }

    jpeg_create_decompress(&cinfo);
    jpeg_mem_src(&cinfo, buf, len);
    jpeg_read_header(&cinfo, TRUE);
    cinfo.out_color_space = JCS_RGB;
    while (cinfo.image_width / cinfo.scale_denom > IMG_MAX || cinfo.image_height / cinfo.scale_denom > IMG_MAX) {
        if (cinfo.scale_denom >= 8) {
            jpeg_destroy_decompress(&cinfo);
            return NULL;
        }
        cinfo.scale_denom *= 2;
    }
    jpeg_start_decompress(&cinfo);
    uint32_t iw = cinfo.output_width, ih = cinfo.output_height;
    rgba = malloc((size_t)iw * ih * 4);
    row = malloc((size_t)iw * 3);
    if (!rgba || !row) longjmp(err.jb, 1);
    while (cinfo.output_scanline < ih) {
        uint32_t y = cinfo.output_scanline;
        JSAMPROW rp = row;
        jpeg_read_scanlines(&cinfo, &rp, 1);
        for (uint32_t x = 0; x < iw; x++) {
            uint8_t *o = rgba + ((size_t)y * iw + x) * 4;
            o[0] = row[x * 3];
            o[1] = row[x * 3 + 1];
            o[2] = row[x * 3 + 2];
            o[3] = 255;
        }
    }
    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);
    free(row);
    *w = (int)iw;
    *h = (int)ih;
    return rgba;
}

/* ------------------------------------------------------------------ WebP */
static uint8_t *decode_webp(const uint8_t *buf, size_t len, int *w, int *h)
{
    int iw, ih;
    if (!WebPGetInfo(buf, len, &iw, &ih) || iw <= 0 || ih <= 0 || iw > IMG_MAX || ih > IMG_MAX) return NULL;
    uint8_t *px = WebPDecodeRGBA(buf, len, &iw, &ih);
    if (!px) return NULL;
    uint8_t *copy = malloc((size_t)iw * ih * 4);
    if (copy) memcpy(copy, px, (size_t)iw * ih * 4);
    WebPFree(px);
    if (!copy) return NULL;
    *w = iw;
    *h = ih;
    return copy;
}

/* ------------------------------------------------------------------ dispatch */
uint8_t *img_decode(const uint8_t *buf, size_t len, int *w, int *h)
{
    *w = *h = 0;
    if (!buf || len < 12) return NULL;
    if (buf[0] == 'B' && buf[1] == 'M') return bmp_decode(buf, (uint32_t)len, w, h);
    if (!memcmp(buf, "GIF8", 4)) return gif_decode(buf, (uint32_t)len, w, h);
    if (buf[0] == 0x89 && !memcmp(buf + 1, "PNG", 3)) return decode_png(buf, len, w, h);
    if (buf[0] == 0xFF && buf[1] == 0xD8 && buf[2] == 0xFF) return decode_jpeg(buf, len, w, h);
    if (!memcmp(buf, "RIFF", 4) && !memcmp(buf + 8, "WEBP", 4)) return decode_webp(buf, len, w, h);
    if (tga_header_ok(buf, (uint32_t)len, len))
        return tga_decode(buf, (uint32_t)len, w, h); /* TGA has no magic; try last */
    return NULL;
}

uint8_t *img_load(const char *path, int *w, int *h)
{
    *w = *h = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = (n > 0 && n <= 32 * 1024 * 1024) ? malloc((size_t)n) : NULL;
    if (buf && fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        buf = NULL;
    }
    fclose(f);
    if (!buf) return NULL;
    uint8_t *rgba = img_decode(buf, (size_t)n, w, h);
    free(buf);
    return rgba;
}

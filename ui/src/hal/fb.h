/* The Linux framebuffer: opened, checked, mapped. */
#ifndef CASCADIA_HAL_FB_H
#define CASCADIA_HAL_FB_H

#include <stdint.h>
#include <stddef.h>

typedef enum {
    FB_FMT_XRGB8888,    /* 32 bpp, R at 16, G at 8, B at 0 (LVGL's own) */
    FB_FMT_XBGR8888,    /* 32 bpp, R at 0: swapped on the way out */
    FB_FMT_RGB565,      /* 16 bpp, 5-6-5 */
} fb_format_t;

typedef struct {
    int fd;
    uint8_t *mem;           /* the visible page, mapped */
    size_t map_len;
    int width, height;      /* visible */
    int bpp;
    int stride;             /* bytes per line, from the driver */
    fb_format_t format;
    char id[17];
    int r_off, g_off, b_off, r_len, g_len, b_len;
} fb_t;

/* 0, or -1 with the reason in err (and nothing left open). */
int fb_open(fb_t *fb, const char *path, char *err, size_t errlen);
void fb_close(fb_t *fb);
const char *fb_format_name(fb_format_t f);
/* Copies an area of LVGL's pixels (src_stride bytes per row, in the
 * display's format) to the screen. */
void fb_blit(fb_t *fb, int x1, int y1, int x2, int y2, const uint8_t *src, int src_stride);
/* Fills the screen black. */
void fb_clear(fb_t *fb);

#endif

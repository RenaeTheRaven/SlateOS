/*
 * The framebuffer, safely: every number the driver reports is checked before
 * anything is mapped or written, and only the visible page is mapped.  The
 * pixel format is read from the driver (bitfield offsets), not assumed.
 */
#include "hal/fb.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

const char *fb_format_name(fb_format_t f)
{
    switch (f) {
    case FB_FMT_XRGB8888: return "XRGB8888";
    case FB_FMT_XBGR8888: return "XBGR8888";
    case FB_FMT_RGB565:   return "RGB565";
    }
    return "?";
}

int fb_open(fb_t *fb, const char *path, char *err, size_t errlen)
{
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;

    memset(fb, 0, sizeof(*fb));
    fb->fd = open(path, O_RDWR | O_CLOEXEC);
    if (fb->fd < 0) {
        snprintf(err, errlen, "open %s: %s", path, strerror(errno));
        return -1;
    }
    if (ioctl(fb->fd, FBIOGET_VSCREENINFO, &v) < 0 || ioctl(fb->fd, FBIOGET_FSCREENINFO, &f) < 0) {
        snprintf(err, errlen, "%s: FBIOGET_*SCREENINFO: %s", path, strerror(errno));
        goto fail;
    }
    memcpy(fb->id, f.id, sizeof(f.id));
    fb->id[16] = 0;
    fb->width = (int)v.xres;
    fb->height = (int)v.yres;
    fb->bpp = (int)v.bits_per_pixel;
    fb->stride = (int)f.line_length;
    fb->r_off = v.red.offset;   fb->r_len = v.red.length;
    fb->g_off = v.green.offset; fb->g_len = v.green.length;
    fb->b_off = v.blue.offset;  fb->b_len = v.blue.length;

    if (f.type != FB_TYPE_PACKED_PIXELS || f.visual != FB_VISUAL_TRUECOLOR) {
        snprintf(err, errlen, "%s: not a packed true-colour framebuffer (type %u visual %u)",
                 path, f.type, f.visual);
        goto fail;
    }
    if (fb->width < 320 || fb->height < 240 || fb->width > 8192 || fb->height > 8192) {
        snprintf(err, errlen, "%s: implausible size %dx%d", path, fb->width, fb->height);
        goto fail;
    }
    if (fb->bpp == 32 && fb->r_len == 8 && fb->g_len == 8 && fb->b_len == 8 && fb->g_off == 8 &&
        fb->r_off == 16 && fb->b_off == 0) {
        fb->format = FB_FMT_XRGB8888;
    } else if (fb->bpp == 32 && fb->r_len == 8 && fb->g_len == 8 && fb->b_len == 8 && fb->g_off == 8 &&
               fb->r_off == 0 && fb->b_off == 16) {
        fb->format = FB_FMT_XBGR8888;
    } else if (fb->bpp == 16 && fb->r_off == 11 && fb->r_len == 5 && fb->g_off == 5 && fb->g_len == 6 &&
               fb->b_off == 0 && fb->b_len == 5) {
        fb->format = FB_FMT_RGB565;
    } else {
        snprintf(err, errlen, "%s: unsupported pixel format: %d bpp, R %d/%d G %d/%d B %d/%d", path,
                 fb->bpp, fb->r_off, fb->r_len, fb->g_off, fb->g_len, fb->b_off, fb->b_len);
        goto fail;
    }
    if (fb->stride < fb->width * (fb->bpp / 8)) {
        snprintf(err, errlen, "%s: stride %d is shorter than a line of %d pixels", path, fb->stride,
                 fb->width);
        goto fail;
    }
    /* Only the visible page, from the panning offset the driver is at. */
    size_t first = (size_t)v.yoffset * fb->stride + (size_t)v.xoffset * (fb->bpp / 8);
    fb->map_len = first + (size_t)fb->stride * fb->height;
    if (fb->map_len > f.smem_len) {
        snprintf(err, errlen, "%s: %zu bytes needed, the driver has %u", path, fb->map_len, f.smem_len);
        goto fail;
    }
    void *m = mmap(NULL, fb->map_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb->fd, 0);
    if (m == MAP_FAILED) {
        snprintf(err, errlen, "mmap %s: %s", path, strerror(errno));
        goto fail;
    }
    fb->mem = (uint8_t *)m + first;
    return 0;
fail:
    close(fb->fd);
    fb->fd = -1;
    return -1;
}

void fb_close(fb_t *fb)
{
    if (fb->mem) {
        size_t first = fb->map_len - (size_t)fb->stride * fb->height;
        munmap(fb->mem - first, fb->map_len);
    }
    if (fb->fd >= 0)
        close(fb->fd);
    fb->mem = NULL;
    fb->fd = -1;
}

void fb_clear(fb_t *fb)
{
    for (int y = 0; y < fb->height; y++)
        memset(fb->mem + (size_t)y * fb->stride, 0, (size_t)fb->width * (fb->bpp / 8));
}

void fb_blit(fb_t *fb, int x1, int y1, int x2, int y2, const uint8_t *src, int src_stride)
{
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x2 >= fb->width) x2 = fb->width - 1;
    if (y2 >= fb->height) y2 = fb->height - 1;
    if (x2 < x1 || y2 < y1)
        return;
    int bpp = fb->bpp / 8;
    size_t n = (size_t)(x2 - x1 + 1) * bpp;
    for (int y = y1; y <= y2; y++) {
        uint8_t *d = fb->mem + (size_t)y * fb->stride + (size_t)x1 * bpp;
        const uint8_t *s = src + (size_t)(y - y1) * src_stride;
        if (fb->format != FB_FMT_XBGR8888) {
            memcpy(d, s, n);
        } else {
            const uint32_t *s32 = (const uint32_t *)s;
            uint32_t *d32 = (uint32_t *)d;
            for (int x = 0; x <= x2 - x1; x++) {
                uint32_t p = s32[x];
                d32[x] = (p & 0xff00ff00u) | ((p >> 16) & 0xff) | ((p & 0xff) << 16);
            }
        }
    }
}

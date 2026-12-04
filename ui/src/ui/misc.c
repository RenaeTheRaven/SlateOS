/* A toast, and the screenshot. */
#include "app.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static lv_obj_t *toast;
static lv_timer_t *toast_timer;

static void toast_hide(lv_timer_t *t)
{
    if (toast) lv_obj_add_flag(toast, LV_OBJ_FLAG_HIDDEN);
    lv_timer_pause(t);
}

void ui_toast(const char *text)
{
    if (!toast) {
        toast = label(lv_layer_top(), F_BODY, C_TEXT, "");
        lv_obj_set_style_bg_opa(toast, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(toast, lv_color_hex(0x1b2346), 0);
        lv_obj_set_style_border_width(toast, 1, 0);
        lv_obj_set_style_border_color(toast, lv_color_hex(C_BORDER), 0);
        lv_obj_set_style_radius(toast, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_pad_hor(toast, 22, 0);
        lv_obj_set_style_pad_ver(toast, 12, 0);
        toast_timer = lv_timer_create(toast_hide, 3000, NULL);
    }
    lv_label_set_text(toast, text);
    lv_obj_remove_flag(toast, LV_OBJ_FLAG_HIDDEN);
    lv_obj_align(toast, LV_ALIGN_BOTTOM_MID, 0, -28);
    lv_timer_reset(toast_timer);
    lv_timer_resume(toast_timer);
    printf("toast: %s\n", text);
}

int ui_screenshot(char *path, int len)
{
    static int n;
    snprintf(path, len, "/root/cascadia-%03d.ppm", ++n);
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fprintf(f, "P6\n%d %d\n255\n", app.fb.width, app.fb.height);
    unsigned char *row = lv_malloc(app.fb.width * 3);
    for (int y = 0; y < app.fb.height; y++) {
        const uint8_t *s = app.fb.mem + (size_t)y * app.fb.stride;
        for (int x = 0; x < app.fb.width; x++) {
            uint8_t r, g, b;
            if (app.fb.bpp == 32) {
                uint32_t p = ((const uint32_t *)s)[x];
                r = (p >> app.fb.r_off) & 0xff; g = (p >> app.fb.g_off) & 0xff; b = (p >> app.fb.b_off) & 0xff;
            } else {
                uint16_t p = ((const uint16_t *)s)[x];
                r = ((p >> 11) & 31) << 3; g = ((p >> 5) & 63) << 2; b = (p & 31) << 3;
            }
            row[x * 3] = r; row[x * 3 + 1] = g; row[x * 3 + 2] = b;
        }
        fwrite(row, 3, app.fb.width, f);
    }
    lv_free(row);
    return fclose(f) == 0 ? 0 : -1;
}

/* The wallpaper: made on the build machine (scripts/make-assets.py) at the
 * screen's size and format, so here it is one read-only mmap -- no decoding,
 * no copy, shared with the page cache of the RAM root.  None (another
 * screen size, no file): NULL, and Start is black. */
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#define WALLPAPER "/usr/share/slate/wallpaper.bin"

/* the wallpaper as it is now (appearance.c), or NULL for black */
const lv_image_dsc_t *wallpaper_get(void) { return appearance_wallpaper(); }

/* a P6 PPM scaled to fill w x h (cropped to it, centred; nearest), as
 * XRGB8888 in d->data (malloc'd: free it).  For a game's cover. */
bool ppm_cover(const char *path, int w, int h, lv_image_dsc_t *d)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    int sw, sh, mx;
    if (fscanf(f, "P6 %d %d %d", &sw, &sh, &mx) != 3 || mx != 255 || sw <= 0 || sh <= 0 || sw > 2048 || sh > 2048) {
        fclose(f);
        return false;
    }
    fgetc(f);
    uint8_t *src = malloc((size_t)sw * sh * 3), *px = malloc((size_t)w * h * 4);
    if (!src || !px || fread(src, 3, (size_t)sw * sh, f) != (size_t)sw * sh) {
        free(src); free(px); fclose(f);
        return false;
    }
    fclose(f);
    /* the larger scale covers the box; the rest is cropped evenly */
    double s = (double)w / sw > (double)h / sh ? (double)w / sw : (double)h / sh;
    double ox = (sw * s - w) / 2, oy = (sh * s - h) / 2;
    for (int y = 0; y < h; y++) {
        int sy = (int)((y + oy) / s);
        if (sy >= sh) sy = sh - 1;
        for (int x = 0; x < w; x++) {
            int sx = (int)((x + ox) / s);
            if (sx >= sw) sx = sw - 1;
            const uint8_t *p = src + ((size_t)sy * sw + sx) * 3;
            uint8_t *q = px + ((size_t)y * w + x) * 4;
            q[0] = p[2]; q[1] = p[1]; q[2] = p[0]; q[3] = 0xff;
        }
    }
    free(src);
    memset(d, 0, sizeof(*d));
    d->header.magic = LV_IMAGE_HEADER_MAGIC;
    d->header.cf = LV_COLOR_FORMAT_XRGB8888;
    d->header.w = w;
    d->header.h = h;
    d->header.stride = w * 4;
    d->data_size = (uint32_t)w * h * 4;
    d->data = px;
    return true;
}

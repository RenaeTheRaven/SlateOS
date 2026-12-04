/*
 * Settings > Personalisation > Wallpaper: the library, the preview, and
 * the ways in (appearance.c does the work).
 *
 *   the library   Slate OS's wallpaper, Black, and every picture in
 *                 /home/slate/Wallpapers, as thumbnails; tap one: preview
 *   preview       the whole screen as it would be; Fill / Fit / Centre,
 *                 dimming 0-80%, Apply or Cancel; Remove for a library one
 *   ways in       Photos and Files ("Set as wallpaper"), Download from a
 *                 URL, the Wi-Fi transfer page (an address and a PIN)
 *   tiles         transparency, one colour or each app's own; Restore
 *                 default appearance
 */
#include "app.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <ifaddrs.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define TW 168
#define TH 126
#define MAX_LIB 24

static lv_obj_t *scr, *grid, *tr_box, *opa_val;
static char lib[MAX_LIB][160];
static int nlib;

/* thumbnails, kept while Slate OS runs (110 KB each) */
static struct { char path[160]; lv_image_dsc_t d; bool tried; } thumbs[MAX_LIB + 1];

static const lv_image_dsc_t *thumb(const char *path)
{
    int slot = -1;
    for (int i = 0; i <= MAX_LIB; i++) {
        if (!strcmp(thumbs[i].path, path)) return thumbs[i].d.data ? &thumbs[i].d : NULL;
        if (slot < 0 && !thumbs[i].path[0]) slot = i;
    }
    if (slot < 0) return NULL;
    snprintf(thumbs[slot].path, sizeof(thumbs[0].path), "%s", path);
    char why[96];
    uint8_t *px = !strcmp(path, "default") ? NULL : appearance_decode(path, "fill", TW, TH, why, sizeof(why));
    if (!strcmp(path, "default")) {
        /* the default is raw already: sampled down here */
        const lv_image_dsc_t *full = NULL;
        FILE *f = fopen("/usr/share/slate/wallpaper.bin", "rb");
        int w = lv_display_get_horizontal_resolution(NULL), h = lv_display_get_vertical_resolution(NULL);
        uint8_t *src = f ? malloc((size_t)w * h * 4) : NULL;
        if (src && fread(src, 4, (size_t)w * h, f) == (size_t)w * h) {
            px = malloc(TW * TH * 4);
            for (int y = 0; px && y < TH; y++)
                for (int x = 0; x < TW; x++)
                    memcpy(px + (y * TW + x) * 4, src + ((size_t)(y * h / TH) * w + x * w / TW) * 4, 4);
        }
        (void)full;
        free(src);
        if (f) fclose(f);
    }
    if (!px) return NULL;
    lv_image_dsc_t *d = &thumbs[slot].d;
    d->header.magic = LV_IMAGE_HEADER_MAGIC;
    d->header.cf = LV_COLOR_FORMAT_XRGB8888;
    d->header.w = TW;
    d->header.h = TH;
    d->header.stride = TW * 4;
    d->data_size = TW * TH * 4;
    d->data = px;
    return d;
}

/* -------------------------------------------------------------- preview --- */

static lv_obj_t *pv_scr, *pv_img, *pv_panel, *pv_dim_val, *pv_modes[3], *pv_remove, *pv_msg;
static lv_obj_t *pv_origin;
static uint8_t *pv_base, *pv_px;
static lv_image_dsc_t pv_dsc;
static appearance_t pv;

static void pv_free(void)
{
    if (pv_img && pv_px) { lv_image_cache_drop(&pv_dsc); lv_obj_add_flag(pv_img, LV_OBJ_FLAG_HIDDEN); }
    free(pv_base);
    free(pv_px);
    pv_base = pv_px = NULL;
}

static void pv_show_px(void)
{
    int w = lv_display_get_horizontal_resolution(NULL), h = lv_display_get_vertical_resolution(NULL);
    if (!pv_base) { lv_obj_add_flag(pv_img, LV_OBJ_FLAG_HIDDEN); return; }
    if (!pv_px) pv_px = malloc((size_t)w * h * 4);
    if (!pv_px) return;
    appearance_dim(pv_px, pv_base, pv.dim);
    pv_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    pv_dsc.header.cf = LV_COLOR_FORMAT_XRGB8888;
    pv_dsc.header.w = w;
    pv_dsc.header.h = h;
    pv_dsc.header.stride = w * 4;
    pv_dsc.data_size = (uint32_t)w * h * 4;
    pv_dsc.data = pv_px;
    lv_image_cache_drop(&pv_dsc);       /* the same buffer, new pixels: draw it again */
    lv_image_set_src(pv_img, &pv_dsc);
    lv_obj_invalidate(pv_img);
    lv_obj_remove_flag(pv_img, LV_OBJ_FLAG_HIDDEN);
}

static const char *const mode_names[3] = {"Fill", "Fit", "Centre"};

static void pv_render(void)
{
    int w = lv_display_get_horizontal_resolution(NULL), h = lv_display_get_vertical_resolution(NULL);
    free(pv_base);
    pv_base = NULL;
    char why[96] = "";
    if (pv.kind == WP_IMAGE) {
        lv_label_set_text(pv_msg, "Preparing...");
        lv_refr_now(NULL);
        static const char *const m[3] = {"fill", "fit", "centre"};
        pv_base = appearance_decode(pv.path, m[pv.mode], w, h, why, sizeof(why));
    } else if (pv.kind == WP_DEFAULT) {
        FILE *f = fopen("/usr/share/slate/wallpaper.bin", "rb");
        pv_base = f ? malloc((size_t)w * h * 4) : NULL;
        if (pv_base && fread(pv_base, 4, (size_t)w * h, f) != (size_t)w * h) { free(pv_base); pv_base = NULL; }
        if (f) fclose(f);
    }
    lv_label_set_text(pv_msg, why);
    for (int i = 0; i < 3; i++)
        lv_obj_set_style_bg_color(pv_modes[i], lv_color_hex(i == (int)pv.mode ? C_ACCENT : C_SURFACE_HI), 0);
    pv_show_px();
}

static void pv_on_mode(lv_event_t *e)
{
    pv.mode = (wp_mode_t)(intptr_t)lv_event_get_user_data(e);
    pv_render();
}

static void pv_on_dim(lv_event_t *e)
{
    pv.dim = lv_slider_get_value(lv_event_get_target_obj(e));
    char b[16];
    snprintf(b, sizeof(b), "%d%%", pv.dim);
    lv_label_set_text(pv_dim_val, b);
    pv_show_px();
}

static void pv_close(void)
{
    pv_free();
    if (pv_origin) lv_screen_load_anim(pv_origin, LV_SCR_LOAD_ANIM_FADE_IN, app_anim_ms(150), 0, false);
    else ui_show_wallpaper();
}

static void pv_on_cancel(lv_event_t *e) { pv_close(); }

static void pv_on_apply(lv_event_t *e)
{
    appearance_t a = appearance;    /* the tiles as they are */
    a.kind = pv.kind;
    a.mode = pv.mode;
    a.dim = pv.dim;
    if (pv.kind == WP_IMAGE) {
        /* from Photos or Files: into the library first */
        if (appearance_import(pv.path, a.path, sizeof(a.path)) != 0) { lv_label_set_text(pv_msg, "Could not copy it to the library"); return; }
    }
    char why[96];
    if (appearance_apply(&a, pv_base, why, sizeof(why)) != 0) { lv_label_set_text(pv_msg, why); return; }
    ui_toast("Wallpaper set");
    pv_free();
    ui_show_start();
}

static void pv_on_remove(lv_event_t *e)
{
    if (pv.kind != WP_IMAGE || strncmp(pv.path, "/home/slate/Wallpapers/", 23)) return;
    if (appearance.kind == WP_IMAGE && !strcmp(appearance.path, pv.path)) {
        lv_label_set_text(pv_msg, "That is the wallpaper now: choose another first");
        return;
    }
    unlink(pv.path);
    for (int i = 0; i <= MAX_LIB; i++)
        if (!strcmp(thumbs[i].path, pv.path)) { free((void *)thumbs[i].d.data); memset(&thumbs[i], 0, sizeof(thumbs[i])); }
    ui_toast("Removed from the library");
    pv_origin = NULL;
    pv_close();
}

static void pv_toggle_panel(lv_event_t *e)
{
    if (lv_obj_has_flag(pv_panel, LV_OBJ_FLAG_HIDDEN)) lv_obj_remove_flag(pv_panel, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(pv_panel, LV_OBJ_FLAG_HIDDEN);
}

static void pv_build(void)
{
    pv_scr = lv_obj_create(NULL);
    lv_obj_remove_style_all(pv_scr);
    lv_obj_set_style_bg_opa(pv_scr, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(pv_scr, lv_color_hex(0), 0);
    lv_obj_add_flag(pv_scr, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(pv_scr, pv_toggle_panel, LV_EVENT_CLICKED, NULL);
    pv_img = lv_image_create(pv_scr);
    lv_obj_set_pos(pv_img, 0, 0);
    lv_obj_remove_flag(pv_img, LV_OBJ_FLAG_CLICKABLE);

    pv_panel = box(pv_scr);
    lv_obj_set_size(pv_panel, 760, LV_SIZE_CONTENT);
    lv_obj_align(pv_panel, LV_ALIGN_BOTTOM_MID, 0, -24);
    lv_obj_set_style_radius(pv_panel, R_TILE + 2, 0);
    lv_obj_set_style_bg_opa(pv_panel, 230, 0);
    lv_obj_set_style_bg_color(pv_panel, lv_color_hex(C_SURFACE), 0);
    lv_obj_set_style_border_width(pv_panel, 1, 0);
    lv_obj_set_style_border_color(pv_panel, lv_color_hex(C_BORDER), 0);
    lv_obj_set_style_pad_all(pv_panel, 16, 0);
    lv_obj_set_style_pad_row(pv_panel, 12, 0);
    lv_obj_set_flex_flow(pv_panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_add_flag(pv_panel, LV_OBJ_FLAG_CLICKABLE);     /* taps on it stay on it */

    lv_obj_t *r = box(pv_panel);
    lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 8, 0);
    for (int i = 0; i < 3; i++) {
        pv_modes[i] = pill_button(r, mode_names[i], C_SURFACE_HI, pv_on_mode, (void *)(intptr_t)i);
        lv_obj_set_style_pad_ver(pv_modes[i], 8, 0);
    }
    lv_obj_t *sp = box(r);
    lv_obj_set_size(sp, 1, 1);
    lv_obj_set_flex_grow(sp, 1);
    pv_remove = pill_icon_button(r, "trash-2", "Remove", C_SURFACE_HI, pv_on_remove, NULL);
    lv_obj_set_style_pad_ver(pv_remove, 8, 0);

    r = box(pv_panel);
    lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 14, 0);
    lv_obj_t *dl = label(r, F_BODY, C_TEXT, "Dim");
    lv_obj_set_style_pad_right(dl, 10, 0);
    lv_obj_t *sl = lv_slider_create(r);
    lv_slider_set_range(sl, 0, 80);
    lv_obj_set_flex_grow(sl, 1);
    lv_obj_set_height(sl, 12);
    lv_obj_set_style_pad_all(sl, 9, LV_PART_KNOB);
    lv_obj_set_ext_click_area(sl, 20);
    lv_obj_add_event_cb(sl, pv_on_dim, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_set_user_data(pv_panel, sl);
    pv_dim_val = label(r, F_BODY, C_MUTED, "0%");
    lv_obj_set_width(pv_dim_val, 52);

    r = box(pv_panel);
    lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 10, 0);
    pv_msg = label(r, F_SMALL, C_AMBER, "");
    lv_obj_set_flex_grow(pv_msg, 1);
    lv_label_set_long_mode(pv_msg, LV_LABEL_LONG_WRAP);
    label(r, F_SMALL, C_DIM, "Tap the picture to hide this");
    pill_button(r, "Cancel", C_SURFACE_HI, pv_on_cancel, NULL);
    pill_icon_button(r, "circle-check", "Apply", C_ACCENT, pv_on_apply, NULL);
}

void ui_wallpaper_preview(wp_kind_t kind, const char *path)
{
    if (!pv_scr) pv_build();
    lv_obj_t *a = lv_screen_active();
    pv_origin = a != pv_scr ? a : pv_origin;
    memset(&pv, 0, sizeof(pv));
    pv.kind = kind;
    if (path) snprintf(pv.path, sizeof(pv.path), "%s", path);
    /* the current settings when previewing the current wallpaper */
    bool same = appearance.kind == kind && (kind != WP_IMAGE || !strcmp(appearance.path, pv.path));
    pv.mode = same ? appearance.mode : WM_FILL;
    pv.dim = same ? appearance.dim : 0;
    lv_slider_set_value(lv_obj_get_user_data(pv_panel), pv.dim, LV_ANIM_OFF);
    char b[16];
    snprintf(b, sizeof(b), "%d%%", pv.dim);
    lv_label_set_text(pv_dim_val, b);
    for (int i = 0; i < 3; i++) {
        if (kind == WP_IMAGE) lv_obj_remove_flag(pv_modes[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(pv_modes[i], LV_OBJ_FLAG_HIDDEN);
    }
    if (kind == WP_IMAGE && !strncmp(pv.path, "/home/slate/Wallpapers/", 23)) lv_obj_remove_flag(pv_remove, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(pv_remove, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(pv_panel, LV_OBJ_FLAG_HIDDEN);
    lv_screen_load(pv_scr);
    pv_render();
}

/* ------------------------------------------------------------- library --- */

static void back(lv_event_t *e) { ui_show_settings(); }

/* the transfer page stays up only while this screen (or its preview) is out */
static void on_unloaded(lv_event_t *e)
{
    if (lv_screen_active() != pv_scr) appearance_transfer_stop();
}

static void on_pick(lv_event_t *e)
{
    const char *p = lv_event_get_user_data(e);
    if (!strcmp(p, "default")) ui_wallpaper_preview(WP_DEFAULT, NULL);
    else if (!strcmp(p, "black")) ui_wallpaper_preview(WP_BLACK, NULL);
    else ui_wallpaper_preview(WP_IMAGE, p);
}

static lv_obj_t *thumb_card(const char *key, const char *title, bool current)
{
    lv_obj_t *k = box(grid);
    lv_obj_set_size(k, TW + 8, TH + 40);
    make_pressable(k);
    lv_obj_set_style_radius(k, R_SMALL, 0);
    lv_obj_set_style_pad_all(k, 4, 0);
    lv_obj_set_style_border_width(k, current ? 2 : 1, 0);
    lv_obj_set_style_border_color(k, lv_color_hex(current ? C_BORDER_HI : C_BORDER), 0);
    lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(k, lv_color_hex(C_SURFACE), 0);
    lv_obj_add_event_cb(k, on_pick, LV_EVENT_CLICKED, (void *)key);
    lv_obj_t *art = box(k);
    lv_obj_set_size(art, TW, TH);
    lv_obj_set_style_radius(art, 6, 0);
    lv_obj_set_style_clip_corner(art, true, 0);
    lv_obj_set_style_bg_opa(art, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(art, lv_color_hex(0), 0);
    lv_obj_remove_flag(art, LV_OBJ_FLAG_CLICKABLE);
    const lv_image_dsc_t *t = strcmp(key, "black") ? thumb(key) : NULL;
    if (t) { lv_obj_t *im = lv_image_create(art); lv_image_set_src(im, t); }
    else if (!strcmp(key, "black")) lv_obj_center(label(art, F_SMALL, C_DIM, "Pure black"));
    else lv_obj_center(icon_img(art, "image", 28, C_DIM));
    lv_obj_t *l = label(k, F_SMALL, current ? C_TEXT : C_MUTED, title);
    lv_obj_set_width(l, TW);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_align(l, LV_ALIGN_BOTTOM_LEFT, 2, -6);
    return k;
}

static void fill_grid(void)
{
    lv_obj_clean(grid);
    thumb_card("default", "Slate OS", appearance.kind == WP_DEFAULT);
    thumb_card("black", "Black", appearance.kind == WP_BLACK);
    nlib = appearance_library(lib, MAX_LIB);
    for (int i = 0; i < nlib; i++)
        thumb_card(lib[i], strrchr(lib[i], '/') + 1, appearance.kind == WP_IMAGE && !strcmp(appearance.path, lib[i]));
}

/* ------------------------------------------------------- ways in --- */

static lv_obj_t *url_dim, *url_ta, *url_kb, *url_msg;

static void url_close(void)
{
    if (url_kb) { lv_obj_delete(url_kb); url_kb = NULL; }
    if (url_dim) { lv_obj_delete(url_dim); url_dim = NULL; }
    url_ta = url_msg = NULL;
}

static void url_done(const char *path, const char *why)
{
    if (!path) {
        if (url_msg) lv_label_set_text(url_msg, why);
        else ui_toast(why);
        return;
    }
    url_close();
    ui_toast("Downloaded to the library");
    ui_wallpaper_preview(WP_IMAGE, path);
}

static void url_go(lv_event_t *e)
{
    const char *u = lv_textarea_get_text(url_ta);
    if (appearance_download(u, url_done) != 0) { lv_label_set_text(url_msg, "An http:// or https:// address, please"); return; }
    lv_label_set_text(url_msg, "Downloading...");
}

static void url_cancel(lv_event_t *e) { url_close(); }

static void on_url(lv_event_t *e)
{
    url_dim = box(lv_layer_top());
    lv_obj_set_size(url_dim, LV_PCT(100), LV_PCT(100));
    lv_obj_add_flag(url_dim, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(url_dim, LV_OPA_80, 0);
    lv_obj_set_style_bg_color(url_dim, lv_color_hex(0), 0);
    lv_obj_t *c = card(url_dim, NULL);
    lv_obj_set_width(c, 640);
    lv_obj_align(c, LV_ALIGN_TOP_MID, 0, 40);
    label(c, F_HEAD, C_TEXT, "Download a picture");
    label(c, F_SMALL, C_MUTED, "A direct link to a PNG, JPEG or BMP, 20 MB at most. Certificates are checked.");
    url_ta = lv_textarea_create(c);
    lv_textarea_set_one_line(url_ta, true);
    lv_textarea_set_placeholder_text(url_ta, "https://");
    lv_textarea_set_max_length(url_ta, 400);
    lv_obj_set_width(url_ta, LV_PCT(100));
    lv_obj_set_style_bg_color(url_ta, lv_color_hex(C_SURFACE_HI), 0);
    lv_obj_set_style_text_color(url_ta, lv_color_hex(C_TEXT), 0);
    lv_obj_set_style_border_color(url_ta, lv_color_hex(C_BORDER_HI), 0);
    url_msg = label(c, F_SMALL, C_AMBER, "");
    lv_obj_t *r = box(c);
    lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 10, 0);
    pill_button(r, "Cancel", C_SURFACE_HI, url_cancel, NULL);
    pill_icon_button(r, "download", "Download", C_ACCENT, url_go, NULL);
    url_kb = lv_keyboard_create(lv_layer_top());
    lv_obj_set_size(url_kb, LV_PCT(100), 300);
    lv_obj_align(url_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(url_kb, url_ta);
    lv_obj_add_event_cb(url_kb, url_go, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(url_kb, url_cancel, LV_EVENT_CANCEL, NULL);
}

/* ctl.c, for tests: the dialog's address, and Download */
bool wallpaper_ui_url(const char *u)
{
    if (!url_dim) on_url(NULL);
    lv_textarea_set_text(url_ta, u);
    url_go(NULL);
    return true;
}

static void on_photos(lv_event_t *e) { ui_show_photos(); }

static void addresses(char *out, int len)
{
    struct ifaddrs *ifs, *i;
    out[0] = 0;
    if (getifaddrs(&ifs)) return;
    for (i = ifs; i; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !strcmp(i->ifa_name, "lo")) continue;
        char ip[32], l[96];
        inet_ntop(AF_INET, &((struct sockaddr_in *)i->ifa_addr)->sin_addr, ip, sizeof(ip));
        snprintf(l, sizeof(l), "%shttp://%s:%d  (%s)", out[0] ? "\n" : "", ip, appearance_transfer_port(),
                 !strncmp(i->ifa_name, "wlan", 4) ? "Wi-Fi" : !strncmp(i->ifa_name, "usb", 3) ? "USB" : i->ifa_name);
        strncat(out, l, len - strlen(out) - 1);
    }
    freeifaddrs(ifs);
}

static void fill_transfer(void);

static void on_transfer(lv_event_t *e)
{
    if (appearance_transfer_pin()) appearance_transfer_stop();
    else if (appearance_transfer_start() != 0) ui_toast("Could not start the transfer page");
    /* the PIN is known at once; the process may end later */
    lv_timer_t *t = lv_timer_create((lv_timer_cb_t)fill_transfer, 300, NULL);
    lv_timer_set_repeat_count(t, 1);
}

static void on_refresh(lv_event_t *e) { fill_grid(); }

static void fill_transfer(void)
{
    if (!tr_box) return;
    lv_obj_clean(tr_box);
    const char *pin = appearance_transfer_pin();
    lv_obj_t *r = box(tr_box);
    lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    label(r, F_LABEL, C_TEXT, "Wi-Fi transfer");
    lv_obj_t *bt = box(r);
    lv_obj_set_size(bt, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(bt, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(bt, 8, 0);
    if (pin) pill_icon_button(bt, "refresh-cw", "Show new", C_SURFACE_HI, on_refresh, NULL);
    pill_icon_button(bt, pin ? "x" : "wifi", pin ? "Stop" : "Start", pin ? C_SURFACE_HI : C_ACCENT, on_transfer, NULL);
    if (!pin) {
        label(tr_box, F_SMALL, C_MUTED, "Send pictures from a phone or a computer on the same network, through a web page.");
        return;
    }
    char a[300], b[400];
    addresses(a, sizeof(a));
    snprintf(b, sizeof(b), "Open in a browser on the same network:\n%s", a[0] ? a : "(no network address yet)");
    label(tr_box, F_BODY, C_TEXT, b);
    snprintf(b, sizeof(b), "PIN  %s", pin);
    label(tr_box, F_HEAD, C_TEXT, b);
    label(tr_box, F_SMALL, C_MUTED, "It stops when you leave this screen, or after 15 minutes. Plain HTTP on your own network.");
}

/* ------------------------------------------------------------- tiles --- */

static const uint32_t swatches[] = {0, 0x2f7fd6, 0x22a2a6, 0x3aa35a, 0x8aa43a, 0xe09a2c, 0xd14d8e, 0xb8323a, 0x8a4fd8, 0x5b6075};

static void on_opa(lv_event_t *e)
{
    int v = lv_slider_get_value(lv_event_get_target_obj(e));
    char b[16];
    snprintf(b, sizeof(b), "%d%%", v);
    lv_label_set_text(opa_val, b);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) appearance_set_tiles(v, appearance.tile_color);
}

static void fill_page(void);
static void on_swatch(lv_event_t *e)
{
    appearance_set_tiles(appearance.tile_opa, (uint32_t)(uintptr_t)lv_event_get_user_data(e));
    fill_page();
}

static void on_reset(lv_event_t *e)
{
    appearance_reset();
    fill_page();
}

/* --------------------------------------------------------------- page --- */

static lv_obj_t *content;

static void fill_page(void)
{
    lv_obj_clean(content);
    lv_obj_t *k = card(content, "WALLPAPER");
    grid = box(k);
    lv_obj_set_size(grid, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(grid, 10, 0);
    lv_obj_set_style_pad_row(grid, 10, 0);
    lv_obj_t *bt = box(k);
    lv_obj_set_size(bt, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(bt, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(bt, 10, 0);
    lv_obj_set_style_pad_row(bt, 10, 0);
    pill_icon_button(bt, "image", "From Photos", C_SURFACE_HI, on_photos, NULL);
    pill_icon_button(bt, "download", "From a URL", C_SURFACE_HI, on_url, NULL);
    label(k, F_SMALL, C_DIM, "Tap one to preview it. Files: tap a picture there. Imports are kept in /home/slate/Wallpapers.");

    tr_box = card(content, NULL);
    fill_transfer();

    k = card(content, "TILES");
    lv_obj_t *r = box(k);
    lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 14, 0);
    lv_obj_t *ol = label(r, F_BODY, C_TEXT, "Opacity");
    lv_obj_set_style_pad_right(ol, 10, 0);
    lv_obj_t *sl = lv_slider_create(r);
    lv_slider_set_range(sl, 40, 100);
    lv_slider_set_value(sl, appearance.tile_opa, LV_ANIM_OFF);
    lv_obj_set_flex_grow(sl, 1);
    lv_obj_set_height(sl, 12);
    lv_obj_set_style_pad_all(sl, 9, LV_PART_KNOB);
    lv_obj_set_ext_click_area(sl, 20);
    lv_obj_add_event_cb(sl, on_opa, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(sl, on_opa, LV_EVENT_RELEASED, NULL);
    char b[16];
    snprintf(b, sizeof(b), "%d%%", appearance.tile_opa);
    opa_val = label(r, F_BODY, C_MUTED, b);
    lv_obj_set_width(opa_val, 52);

    label(k, F_BODY, C_TEXT, "Colour");
    r = box(k);
    lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(r, 10, 0);
    lv_obj_set_style_pad_row(r, 10, 0);
    for (unsigned i = 0; i < sizeof(swatches) / sizeof(swatches[0]); i++) {
        bool on = appearance.tile_color == swatches[i];
        lv_obj_t *s = box(r);
        lv_obj_set_size(s, i ? 52 : 136, 52);
        make_pressable(s);
        lv_obj_set_style_radius(s, R_SMALL, 0);
        lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(s, lv_color_hex(i ? swatches[i] : C_SURFACE_HI), 0);
        lv_obj_set_style_border_width(s, on ? 3 : 1, 0);
        lv_obj_set_style_border_color(s, lv_color_hex(on ? 0xffffff : C_BORDER), 0);
        if (!i) lv_obj_center(label(s, F_SMALL, C_TEXT, "Each app's own"));
        lv_obj_add_event_cb(s, on_swatch, LV_EVENT_CLICKED, (void *)(uintptr_t)swatches[i]);
    }

    k = card(content, NULL);
    r = box(k);
    lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    label(r, F_BODY, C_TEXT, "The Slate OS wallpaper, no dimming, the tiles as they came");
    pill_icon_button(r, "refresh-cw", "Restore default appearance", C_SURFACE_HI, on_reset, NULL);

    fill_grid();
}

void ui_show_wallpaper(void)
{
    if (!scr) {
        scr = theme_screen();
        content = subscreen_crumb(scr, "Settings", "Wallpaper", back);
        lv_obj_add_event_cb(scr, on_unloaded, LV_EVENT_SCREEN_UNLOADED, NULL);
    }
    fill_page();
    if (lv_screen_active() != scr) lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_MOVE_LEFT, app_anim_ms(200), 0, false);
}

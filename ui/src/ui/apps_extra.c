/* The small built-in apps of the design: Files (read only), Photos (PNG, JPEG, BMP, PPM:
 * the screenshots), Notes (one note) and Calculator. */
#include "app.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static void back(lv_event_t *e) { ui_show_start(); }
static void show(lv_obj_t *s) { lv_screen_load_anim(s, LV_SCR_LOAD_ANIM_MOVE_LEFT, app_anim_ms(200), 0, false); }

static lv_obj_t *row(lv_obj_t *parent, const char *ic, uint32_t ic_color, const char *text, const char *right)
{
    lv_obj_t *r = box(parent);
    lv_obj_set_size(r, LV_PCT(100), 56);
    make_pressable(r);
    lv_obj_set_style_radius(r, R_SMALL, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(r, lv_color_hex(C_SURFACE), 0);
    lv_obj_set_style_border_width(r, 1, 0);
    lv_obj_set_style_border_color(r, lv_color_hex(C_BORDER), 0);
    lv_obj_set_style_pad_hor(r, 16, 0);
    lv_obj_align(icon_img(r, ic, 28, ic_color), LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *l = label(r, F_LABEL, C_TEXT, text);
    lv_obj_set_width(l, 560);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 44, 0);
    if (right) lv_obj_align(label(r, F_SMALL, C_MUTED, right), LV_ALIGN_RIGHT_MID, 0, 0);
    return r;
}

/* -------------------------------------------------------------- Files --- */

static lv_obj_t *fi_scr, *fi_list, *fi_path;
static char fi_dir[512] = "/root";

static void fi_fill(void);

static void fi_open(lv_event_t *e)
{
    const char *name = lv_event_get_user_data(e);
    char p[512];
    if (!strcmp(name, "..")) {
        char *s = strrchr(fi_dir, '/');
        if (s && s != fi_dir) *s = 0; else snprintf(fi_dir, sizeof(fi_dir), "/");
    } else {
        snprintf(p, sizeof(p), "%s%s%s", fi_dir, strcmp(fi_dir, "/") ? "/" : "", name);
        struct stat st;
        if (stat(p, &st) == 0 && S_ISDIR(st.st_mode)) snprintf(fi_dir, sizeof(fi_dir), "%s", p);
        else {
            if (appearance_is_picture(p)) ui_wallpaper_preview(WP_IMAGE, p);   /* a picture: as wallpaper? */
            return;
        }
    }
    fi_fill();
}

static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void fi_fill(void)
{
    static char names[200][64];
    static char *sorted[200];
    lv_obj_clean(fi_list);
    lv_label_set_text(fi_path, fi_dir);
    if (strcmp(fi_dir, "/")) lv_obj_add_event_cb(row(fi_list, "chevron-left", C_MUTED, "..", NULL), fi_open, LV_EVENT_CLICKED, "..");
    DIR *d = opendir(fi_dir);
    int n = 0;
    struct dirent *e;
    while (d && (e = readdir(d)) && n < 200) {
        if (e->d_name[0] == '.') continue;
        snprintf(names[n], sizeof(names[0]), "%s", e->d_name);
        sorted[n] = names[n];
        n++;
    }
    if (d) closedir(d);
    qsort(sorted, n, sizeof(char *), by_name);
    for (int i = 0; i < n; i++) {
        char p[600], sz[24] = "";
        struct stat st;
        snprintf(p, sizeof(p), "%s/%s", fi_dir, sorted[i]);
        bool dir = stat(p, &st) == 0 && S_ISDIR(st.st_mode);
        if (!dir) {
            if (st.st_size >= 1 << 20) snprintf(sz, sizeof(sz), "%.1f MB", st.st_size / 1048576.0);
            else snprintf(sz, sizeof(sz), "%.1f KB", st.st_size / 1024.0);
        }
        bool pic = !dir && appearance_is_picture(sorted[i]);
        lv_obj_t *r = row(fi_list, dir ? "folder" : pic ? "image" : "file", dir ? C_AMBER : pic ? C_TEAL : C_MUTED, sorted[i], dir ? NULL : sz);
        lv_obj_add_event_cb(r, fi_open, LV_EVENT_CLICKED, sorted[i]);
    }
    if (!n) label(fi_list, F_BODY, C_MUTED, d ? "Empty." : "Cannot be read.");
}

void ui_show_files(void)
{
    if (!fi_scr) {
        fi_scr = theme_screen();
        lv_obj_t *c = subscreen(fi_scr, "Files", back);
        fi_path = label(c, F_BODY, C_MUTED, "");
        fi_list = box(c);
        lv_obj_set_size(fi_list, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(fi_list, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(fi_list, 8, 0);
    }
    fi_fill();
    show(fi_scr);
}

/* ------------------------------------------------------------- Photos --- */

static lv_obj_t *ph_scr, *ph_list, *ph_view, *ph_img;
static lv_image_dsc_t ph_dsc;
static uint8_t *ph_px;
static char ph_names[64][128];

/* a P6 PPM, fitted into w x h (nearest), XRGB8888 */
static int load_ppm(const char *path, int maxw, int maxh)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    int w, h, mx;
    if (fscanf(f, "P6 %d %d %d", &w, &h, &mx) != 3 || mx != 255 || w <= 0 || h <= 0 || w > 4096 || h > 4096) {
        fclose(f);
        return -1;
    }
    fgetc(f);
    uint8_t *src = malloc((size_t)w * h * 3);
    if (!src || fread(src, 3, (size_t)w * h, f) != (size_t)w * h) { free(src); fclose(f); return -1; }
    fclose(f);
    double s = (double)maxw / w < (double)maxh / h ? (double)maxw / w : (double)maxh / h;
    if (s > 1) s = 1;
    int ow = (int)(w * s), oh = (int)(h * s);
    free(ph_px);
    ph_px = malloc((size_t)ow * oh * 4);
    if (!ph_px) { free(src); return -1; }
    for (int y = 0; y < oh; y++)
        for (int x = 0; x < ow; x++) {
            const uint8_t *p = src + ((size_t)(y / s) * w + (size_t)(x / s)) * 3;
            uint8_t *d = ph_px + ((size_t)y * ow + x) * 4;
            d[0] = p[2]; d[1] = p[1]; d[2] = p[0]; d[3] = 0xff;
        }
    free(src);
    memset(&ph_dsc, 0, sizeof(ph_dsc));
    ph_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    ph_dsc.header.cf = LV_COLOR_FORMAT_XRGB8888;
    ph_dsc.header.w = ow;
    ph_dsc.header.h = oh;
    ph_dsc.header.stride = ow * 4;
    ph_dsc.data_size = (uint32_t)ow * oh * 4;
    ph_dsc.data = ph_px;
    return 0;
}

static void ph_close(lv_event_t *e)
{
    lv_obj_add_flag(ph_view, LV_OBJ_FLAG_HIDDEN);
    lv_image_set_src(ph_img, NULL);
    free(ph_px);
    ph_px = NULL;
}

static const char *ph_cur;

static void ph_open(lv_event_t *e)
{
    const char *p = lv_event_get_user_data(e);
    size_t l = strlen(p);
    if (l > 4 && !strcasecmp(p + l - 4, ".ppm")) {
        if (load_ppm(p, 1024, 700) != 0) { ui_toast("Cannot open that picture"); return; }
    } else {
        /* PNG, JPEG, BMP: decoded by slate-image, as slate (appearance.c) */
        char why[96];
        uint8_t *px = appearance_decode(p, "fit", 1024, 700, why, sizeof(why));
        if (!px) { ui_toast(why); return; }
        free(ph_px);
        ph_px = px;
        memset(&ph_dsc, 0, sizeof(ph_dsc));
        ph_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
        ph_dsc.header.cf = LV_COLOR_FORMAT_XRGB8888;
        ph_dsc.header.w = 1024;
        ph_dsc.header.h = 700;
        ph_dsc.header.stride = 1024 * 4;
        ph_dsc.data_size = 1024 * 700 * 4;
        ph_dsc.data = ph_px;
    }
    ph_cur = p;
    lv_image_set_src(ph_img, &ph_dsc);
    lv_obj_remove_flag(ph_view, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(ph_view);
}

static void ph_wallpaper(lv_event_t *e)
{
    if (!ph_cur) return;
    char p[200];
    snprintf(p, sizeof(p), "%s", ph_cur);
    ph_close(e);
    ui_wallpaper_preview(WP_IMAGE, p);
}

static void ph_scan_dir(const char *dir, int *n)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    while (d && (e = readdir(d)) && *n < 64) {
        if (e->d_name[0] == '.' || !appearance_is_picture(e->d_name)) continue;
        snprintf(ph_names[*n], sizeof(ph_names[0]), "%s/%s", dir, e->d_name);
        (*n)++;
    }
    if (d) closedir(d);
}

void ui_show_photos(void)
{
    if (!ph_scr) {
        ph_scr = theme_screen();
        lv_obj_t *c = subscreen(ph_scr, "Photos", back);
        ph_list = box(c);
        lv_obj_set_size(ph_list, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(ph_list, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(ph_list, 8, 0);
        ph_view = box(ph_scr);
        lv_obj_add_flag(ph_view, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_size(ph_view, LV_PCT(100), LV_PCT(100));
        lv_obj_set_style_bg_opa(ph_view, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(ph_view, lv_color_hex(0), 0);
        lv_obj_add_event_cb(ph_view, ph_close, LV_EVENT_CLICKED, NULL);
        ph_img = lv_image_create(ph_view);
        lv_obj_center(ph_img);
        lv_obj_t *h = label(ph_view, F_SMALL, C_MUTED, "Tap to close");
        lv_obj_align(h, LV_ALIGN_BOTTOM_LEFT, 24, -24);
        lv_obj_t *wb = pill_icon_button(ph_view, "palette", "Set as wallpaper", C_ACCENT, ph_wallpaper, NULL);
        lv_obj_align(wb, LV_ALIGN_BOTTOM_RIGHT, -20, -14);
    }
    lv_obj_clean(ph_list);
    int n = 0;
    ph_scan_dir("/root", &n);
    ph_scan_dir("/root/Pictures", &n);
    ph_scan_dir("/home/slate/Wallpapers", &n);
    for (int i = 0; i < n; i++) {
        const char *b = strrchr(ph_names[i], '/');
        lv_obj_add_event_cb(row(ph_list, "image", C_AMBER, b ? b + 1 : ph_names[i], NULL), ph_open, LV_EVENT_CLICKED,
                            ph_names[i]);
    }
    if (!n) label(ph_list, F_BODY, C_MUTED, "No pictures yet: screenshots, /root/Pictures and the wallpaper library (PNG, JPEG, BMP, PPM) appear here.");
    show(ph_scr);
}

/* -------------------------------------------------------------- Notes --- */

#define NOTE "/root/Notes/note.txt"
static lv_obj_t *no_scr, *no_ta, *no_kb;

static void no_save(lv_event_t *e)
{
    mkdir("/root/Notes", 0755);
    FILE *f = fopen(NOTE, "w");
    if (f) { fputs(lv_textarea_get_text(no_ta), f); fclose(f); ui_toast("Saved to " NOTE " (RAM)"); }
    else ui_toast("Could not save");
}

static void no_kb_toggle(lv_event_t *e)
{
    if (lv_obj_has_flag(no_kb, LV_OBJ_FLAG_HIDDEN)) lv_obj_remove_flag(no_kb, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(no_kb, LV_OBJ_FLAG_HIDDEN);
}

static void no_kb_done(lv_event_t *e) { lv_obj_add_flag(no_kb, LV_OBJ_FLAG_HIDDEN); }

void ui_show_notes(void)
{
    if (!no_scr) {
        no_scr = theme_screen();
        lv_obj_t *c = subscreen(no_scr, "Notes", back);
        lv_obj_t *bar = box(c);
        lv_obj_set_size(bar, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(bar, 12, 0);
        pill_icon_button(bar, "keyboard", "Keyboard", C_SURFACE_HI, no_kb_toggle, NULL);
        pill_icon_button(bar, "download", "Save", C_ACCENT, no_save, NULL);
        no_ta = lv_textarea_create(c);
        lv_obj_set_size(no_ta, LV_PCT(100), 300);
        lv_obj_set_style_bg_color(no_ta, lv_color_hex(C_SURFACE), 0);
        lv_obj_set_style_border_color(no_ta, lv_color_hex(C_BORDER), 0);
        lv_obj_set_style_text_font(no_ta, F_LABEL, 0);
        lv_textarea_set_placeholder_text(no_ta, "Write something...");
        no_kb = lv_keyboard_create(no_scr);
        lv_obj_set_size(no_kb, LV_PCT(100), 300);
        lv_obj_align(no_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_keyboard_set_textarea(no_kb, no_ta);
        lv_obj_add_flag(no_kb, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_event_cb(no_kb, no_kb_done, LV_EVENT_READY, NULL);
        lv_obj_add_event_cb(no_kb, no_kb_done, LV_EVENT_CANCEL, NULL);
        FILE *f = fopen(NOTE, "r");
        if (f) {
            static char b[8192];
            size_t n = fread(b, 1, sizeof(b) - 1, f);
            b[n] = 0;
            fclose(f);
            lv_textarea_set_text(no_ta, b);
        }
    }
    show(no_scr);
}

/* --------------------------------------------------------- Calculator --- */

static lv_obj_t *ca_scr, *ca_disp;
static char ca_expr[64];

/* + - * / with precedence, left to right */
static const char *cp;
static double ca_term(void);
static double ca_num(void)
{
    if (*cp == '-') { cp++; return -ca_num(); }
    char *end;
    double v = strtod(cp, &end);
    cp = end;
    return v;
}
static double ca_term(void)
{
    double v = ca_num();
    while (*cp == '*' || *cp == '/') {
        char op = *cp++;
        double r = ca_num();
        v = op == '*' ? v * r : v / r;
    }
    return v;
}
static double ca_eval(const char *s)
{
    cp = s;
    double v = ca_term();
    while (*cp == '+' || *cp == '-') {
        char op = *cp++;
        double r = ca_term();
        v = op == '+' ? v + r : v - r;
    }
    return v;
}

static void ca_key(lv_event_t *e)
{
    lv_obj_t *m = lv_event_get_target_obj(e);
    const char *k = lv_buttonmatrix_get_button_text(m, lv_buttonmatrix_get_selected_button(m));
    if (!k) return;
    size_t n = strlen(ca_expr);
    if (!strcmp(k, "C")) ca_expr[0] = 0;
    else if (!strcmp(k, LV_SYMBOL_BACKSPACE)) { if (n) ca_expr[n - 1] = 0; }
    else if (!strcmp(k, "=")) {
        double v = ca_eval(ca_expr);
        if (v != v || v > 1e15 || v < -1e15) snprintf(ca_expr, sizeof(ca_expr), "Error");
        else snprintf(ca_expr, sizeof(ca_expr), "%.10g", v);
    } else if (n < sizeof(ca_expr) - 2) {
        if (!strcmp(ca_expr, "Error")) ca_expr[0] = 0;
        strncat(ca_expr, !strcmp(k, "x") ? "*" : k, sizeof(ca_expr) - strlen(ca_expr) - 1);
    }
    char shown[80];
    snprintf(shown, sizeof(shown), "%s", ca_expr[0] ? ca_expr : "0");
    for (char *c = shown; *c; c++) if (*c == '*') *c = 'x';
    lv_label_set_text(ca_disp, shown);
}

void ui_show_calculator(void)
{
    static const char *map[] = {"C", LV_SYMBOL_BACKSPACE, "/", "x", "\n", "7", "8", "9", "-", "\n", "4", "5", "6", "+", "\n",
                                "1", "2", "3", "=", "\n", "0", ".", "", ""};
    if (!ca_scr) {
        ca_scr = theme_screen();
        subscreen(ca_scr, "Calculator", back);
        ca_disp = label(ca_scr, F_HUGE, C_TEXT, "0");
        lv_obj_set_width(ca_disp, 560);
        lv_obj_set_style_text_align(ca_disp, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(ca_disp, LV_ALIGN_TOP_MID, 0, 100);
        lv_obj_t *m = lv_buttonmatrix_create(ca_scr);
        lv_buttonmatrix_set_map(m, map);
        lv_obj_set_size(m, 560, 520);
        lv_obj_align(m, LV_ALIGN_BOTTOM_MID, 0, -20);
        lv_obj_set_style_bg_opa(m, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(m, 0, 0);
        lv_obj_set_style_pad_all(m, 0, 0);
        lv_obj_set_style_pad_gap(m, 12, 0);
        lv_obj_set_style_text_font(m, F_HEAD, LV_PART_ITEMS);
        lv_obj_set_style_radius(m, R_TILE, LV_PART_ITEMS);
        lv_obj_set_style_bg_color(m, lv_color_hex(C_SURFACE_HI), LV_PART_ITEMS);
        lv_obj_set_style_shadow_width(m, 0, LV_PART_ITEMS);
        lv_obj_add_event_cb(m, ca_key, LV_EVENT_VALUE_CHANGED, NULL);
        lv_buttonmatrix_set_button_ctrl(m, 18, LV_BUTTONMATRIX_CTRL_HIDDEN);
        lv_buttonmatrix_set_button_ctrl(m, 19, LV_BUTTONMATRIX_CTRL_HIDDEN);
    }
    show(ca_scr);
}

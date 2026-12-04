/*
 * The look.  Cheap to draw in software: flat or two-stop gradients, no
 * shadows, no blur; press feedback is an outline on the pressed object only.
 */
#include "ui/theme.h"

#include "app.h"
#include "icons.h"
#include "ui/ui.h"

#include <string.h>

extern const lv_image_dsc_t img_logo_28, img_logo_40;

const lv_font_t *F_SMALL, *F_BODY, *F_LABEL, *F_TITLE, *F_HEAD, *F_BIG, *F_HUGE;

static lv_style_t st_pressed;

void theme_init(void)
{
    F_SMALL = &lv_font_montserrat_12;
    F_BODY = &lv_font_montserrat_16;
    F_LABEL = &lv_font_montserrat_20;
    F_TITLE = &lv_font_montserrat_24;
    F_HEAD = &lv_font_montserrat_28;
    F_BIG = &lv_font_montserrat_40;
    F_HUGE = &lv_font_montserrat_48;

    lv_display_t *d = lv_display_get_default();
    lv_theme_t *th = lv_theme_default_init(d, lv_color_hex(C_ACCENT), lv_color_hex(C_TEAL), true, F_BODY);
    lv_display_set_theme(d, th);

    lv_style_init(&st_pressed);
    lv_style_set_border_color(&st_pressed, lv_color_hex(C_BORDER_HI));
    lv_style_set_border_opa(&st_pressed, LV_OPA_COVER);
    lv_style_set_border_width(&st_pressed, 2);
}

lv_obj_t *theme_screen(void)
{
    lv_obj_t *s = lv_obj_create(NULL);
    lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(s, lv_color_hex(C_TEXT), 0);
    lv_obj_set_style_pad_all(s, 0, 0);
    return s;
}

lv_obj_t *box(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return o;
}

lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, text);
    return l;
}

const lv_image_dsc_t *icon_dsc(const char *name, int size)
{
    for (const icon_entry_t *e = icon_table; e->name; e++)
        if (!strcmp(e->name, name)) return size >= 44 ? e->s44 : size >= 28 ? e->s28 : e->s20;
    return NULL;
}

lv_obj_t *icon_img(lv_obj_t *parent, const char *name, int size, uint32_t color)
{
    lv_obj_t *i = lv_image_create(parent);
    const lv_image_dsc_t *d = icon_dsc(name, size);
    if (!d) d = icon_dsc("square", size);
    lv_image_set_src(i, d);
    /* A8: drawn in the recolour */
    lv_obj_set_style_image_recolor(i, lv_color_hex(color), 0);
    lv_obj_set_style_image_recolor_opa(i, LV_OPA_COVER, 0);
    lv_obj_remove_flag(i, LV_OBJ_FLAG_CLICKABLE);
    return i;
}

lv_obj_t *icon(lv_obj_t *parent, const char *name, uint32_t color, int size)
{
    lv_obj_t *b = box(parent);
    lv_obj_set_size(b, size, size);
    lv_obj_set_style_radius(b, size / 5, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(color), 0);
    lv_obj_set_style_bg_grad_color(b, lv_color_darken(lv_color_hex(color), 50), 0);
    lv_obj_set_style_bg_grad_dir(b, LV_GRAD_DIR_VER, 0);
    lv_obj_center(icon_img(b, name, size >= 72 ? 44 : size >= 48 ? 28 : 20, 0xffffff));
    return b;
}

void make_pressable(lv_obj_t *obj)
{
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_style(obj, &st_pressed, LV_STATE_PRESSED);
}

lv_obj_t *pill_icon_button(lv_obj_t *parent, const char *icon_name, const char *text, uint32_t color,
                           lv_event_cb_t cb, void *user)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(color), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_pad_hor(b, 20, 0);
    lv_obj_set_style_pad_ver(b, 11, 0);
    lv_obj_set_style_pad_column(b, 10, 0);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    if (icon_name) icon_img(b, icon_name, 20, C_TEXT);
    lv_obj_t *l = lv_label_create(b);
    lv_obj_set_style_text_font(l, F_BODY, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(C_TEXT), 0);
    lv_label_set_text(l, text);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
    return b;
}

lv_obj_t *pill_button(lv_obj_t *parent, const char *text, uint32_t color, lv_event_cb_t cb, void *user)
{
    return pill_icon_button(parent, NULL, text, color, cb, user);
}

lv_obj_t *subscreen_crumb(lv_obj_t *scr, const char *title, const char *crumb, lv_event_cb_t back_cb)
{
    int w = lv_display_get_horizontal_resolution(NULL), h = lv_display_get_vertical_resolution(NULL);
    lv_obj_t *back = lv_button_create(scr);
    lv_obj_set_pos(back, MARGIN - 6, 20);
    lv_obj_set_size(back, 48, 48);
    lv_obj_set_style_bg_color(back, lv_color_hex(C_SURFACE), 0);
    lv_obj_set_style_border_width(back, 1, 0);
    lv_obj_set_style_border_color(back, lv_color_hex(C_BORDER), 0);
    lv_obj_set_style_shadow_width(back, 0, 0);
    lv_obj_set_style_radius(back, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_ext_click_area(back, 10);
    lv_obj_center(icon_img(back, "chevron-left", 28, C_TEXT));
    lv_obj_add_event_cb(back, back_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *t = label(scr, F_TITLE, C_TEXT, title);
    lv_obj_align_to(t, back, LV_ALIGN_OUT_RIGHT_MID, 16, 0);
    if (crumb) {
        lv_obj_t *ch = icon_img(scr, "chevron-right", 20, C_DIM);
        lv_obj_align_to(ch, t, LV_ALIGN_OUT_RIGHT_MID, 10, 1);
        lv_obj_t *c = label(scr, F_LABEL, C_MUTED, crumb);
        lv_obj_align_to(c, ch, LV_ALIGN_OUT_RIGHT_MID, 10, -1);
    }

    lv_obj_t *content = lv_obj_create(scr);
    lv_obj_remove_style_all(content);
    lv_obj_set_pos(content, 0, 88);
    lv_obj_set_size(content, w, h - 88);
    lv_obj_set_style_pad_hor(content, MARGIN, 0);
    lv_obj_set_style_pad_bottom(content, 28, 0);
    lv_obj_set_style_pad_row(content, GAP, 0);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(content, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(content, LV_SCROLLBAR_MODE_ACTIVE);
    return content;
}

lv_obj_t *subscreen(lv_obj_t *scr, const char *title, lv_event_cb_t back_cb)
{
    return subscreen_crumb(scr, title, NULL, back_cb);
}

void screen_opened(lv_obj_t **origin, lv_obj_t *self)
{
    lv_obj_t *a = lv_screen_active();
    if (a != self) *origin = a;
}

void screen_back(lv_obj_t *origin)
{
    if (origin && origin != lv_screen_active())
        lv_screen_load_anim(origin, LV_SCR_LOAD_ANIM_MOVE_RIGHT, app_anim_ms(200), 0, false);
    else
        ui_show_start();
}

lv_obj_t *card(lv_obj_t *parent, const char *heading)
{
    lv_obj_t *c = box(parent);
    lv_obj_set_width(c, LV_PCT(100));
    lv_obj_set_height(c, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(c, R_TILE + 2, 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(c, lv_color_hex(C_SURFACE), 0);
    lv_obj_set_style_border_width(c, 1, 0);
    lv_obj_set_style_border_color(c, lv_color_hex(C_BORDER), 0);
    lv_obj_set_style_pad_all(c, 20, 0);
    lv_obj_set_style_pad_row(c, 12, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    if (heading) label(c, F_SMALL, C_MUTED, heading);
    return c;
}

lv_obj_t *logo(lv_obj_t *parent, int size)
{
    lv_obj_t *i = lv_image_create(parent);
    lv_image_set_src(i, size >= 40 ? &img_logo_40 : &img_logo_28);
    lv_obj_remove_flag(i, LV_OBJ_FLAG_CLICKABLE);
    return i;
}

lv_obj_t *wordmark(lv_obj_t *parent)
{
    lv_obj_t *r = box(parent);
    lv_obj_set_size(r, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 8, 0);
    logo(r, 40);
    lv_obj_t *s = label(r, F_HEAD, C_TEXT, "Slate");
    lv_obj_t *o = label(r, F_HEAD, C_ACCENT_2, "OS");
    lv_obj_set_style_pad_left(o, 0, 0);
    (void)s;
    return r;
}

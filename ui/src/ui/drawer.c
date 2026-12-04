/* All apps: every application but the games (those are the Games tab,
 * home.c), by name under its letter; tap one to open it, its pin button to
 * put it on Start or take it off. */
#include "app.h"
#include "ui/apps.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static lv_obj_t *scr, *list;

static void back(lv_event_t *e) { ui_show_start(); }

static void on_open(lv_event_t *e) { apps_launch(lv_event_get_user_data(e)); }

static void set_pin_button(lv_obj_t *b, bool pinned)
{
    /* the button's children: its icon (0), its label (1) */
    lv_image_set_src(lv_obj_get_child(b, 0), icon_dsc(pinned ? "circle-check" : "pin", 20));
    lv_label_set_text(lv_obj_get_child(b, 1), pinned ? "On Start" : "Pin to Start");
    lv_obj_set_style_bg_color(b, lv_color_hex(pinned ? C_SURFACE_HI : C_ACCENT), 0);
}

static void on_pin(lv_event_t *e)
{
    capp_t *a = lv_event_get_user_data(e);
    bool pinned = start_is_pinned(a->id);
    if (pinned) start_unpin(a->id); else start_pin(a->id);
    set_pin_button(lv_event_get_current_target_obj(e), !pinned);
    lv_event_stop_bubbling(e);
}

static void fill(void)
{
    lv_obj_clean(list);
    char letter = 0;
    bool first = true;
    for (int i = 0; i < apps_count(); i++) {
        capp_t *a = apps_get(i);
        if (a->game || !strcmp(a->id, "games")) continue;
        char l = (char)toupper((unsigned char)a->name[0]);
        if (l != letter) {
            letter = l;
            char s[2] = {l, 0};
            lv_obj_t *h = label(list, F_TITLE, C_ACCENT, s);
            lv_obj_set_style_pad_top(h, first ? 0 : 10, 0);
            first = false;
        }
        lv_obj_t *r = box(list);
        lv_obj_set_size(r, LV_PCT(100), 64);
        lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_radius(r, 8, 0);
        lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_opa(r, LV_OPA_COVER, LV_STATE_PRESSED);
        lv_obj_set_style_bg_color(r, lv_color_hex(C_SURFACE), LV_STATE_PRESSED);
        lv_obj_add_event_cb(r, on_open, LV_EVENT_CLICKED, a);
        lv_obj_t *ic = icon(r, a->icon, a->color, 52);
        lv_obj_align(ic, LV_ALIGN_LEFT_MID, 4, 0);
        lv_obj_t *n = label(r, F_LABEL, C_TEXT, a->name);
        lv_obj_align(n, LV_ALIGN_LEFT_MID, 74, 0);
        lv_obj_t *b = pill_icon_button(r, "pin", "", C_ACCENT, on_pin, a);
        lv_obj_align(b, LV_ALIGN_RIGHT_MID, -4, 0);
        set_pin_button(b, start_is_pinned(a->id));
    }
}

void ui_show_drawer(void)
{
    if (!scr) {
        scr = theme_screen();
        lv_obj_t *c = subscreen(scr, "All apps", back);
        library_tabs(scr, false);
        list = box(c);
        lv_obj_set_size(list, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(list, 6, 0);
    }
    fill();
    lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_MOVE_LEFT, app_anim_ms(200), 0, false);
}

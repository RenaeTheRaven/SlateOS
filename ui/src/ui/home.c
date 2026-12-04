/*
 * The Home button, Recent apps and the Games library.
 *
 *   Home once      Start, from anywhere: an app that has the screen is ended
 *   Home twice     Recent apps
 *   Home held      AURA (its placeholder until AURA is installed)
 *   Home x3        the way out: ends an app that has the screen, or, with
 *                  none, leaves Slate OS for the console (as in v0.1)
 *
 * The presses come from p105-keys, which holds the buttons grabbed so that
 * no app can take them (hal/keys.h).  Ending, not pausing, an app on Home:
 * a fullscreen app has the framebuffer and the touchscreen to itself, and a
 * stopped one would keep its grab on the touchscreen.
 */
#include "app.h"
#include "ui/apps.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------- the button --- */

void ui_home_button(home_action_t a)
{
    bool ext = apps_external_running();
    printf("home: %s%s\n", home_action_name(a), ext ? " (ending the running app)" : "");
    if (ext) apps_external_stop();
    switch (a) {
    case HOME_SINGLE: ui_show_start(); break;
    case HOME_DOUBLE: ui_show_recents(); break;
    case HOME_LONG: apps_launch(apps_find("aura")); break;
    case HOME_TRIPLE:
        if (!ext) app_quit("Home x3");
        break;
    default: break;
    }
}

/* ------------------------------------------------------------- covers --- */

#define COVER_W 224
#define COVER_H 140

static struct { char path[160]; lv_image_dsc_t d; } covers[16];

static const lv_image_dsc_t *cover_for(const capp_t *a)
{
    if (!a->cover[0]) return NULL;
    int free_slot = -1;
    for (int i = 0; i < 16; i++) {
        if (!strcmp(covers[i].path, a->cover)) return covers[i].d.data ? &covers[i].d : NULL;
        if (!covers[i].path[0] && free_slot < 0) free_slot = i;
    }
    if (free_slot < 0) return NULL;
    snprintf(covers[free_slot].path, sizeof(covers[0].path), "%s", a->cover);
    if (!ppm_cover(a->cover, COVER_W, COVER_H, &covers[free_slot].d)) {
        printf("games: no cover at %s\n", a->cover);
        return NULL;
    }
    return &covers[free_slot].d;
}

/* the art of a card: the cover, or the app's colour with its icon */
static lv_obj_t *card_art(lv_obj_t *parent, const capp_t *a, int w, int h)
{
    const lv_image_dsc_t *c = (w == COVER_W && h == COVER_H) ? cover_for(a) : NULL;
    lv_obj_t *art = box(parent);
    lv_obj_set_size(art, w, h);
    lv_obj_set_style_radius(art, R_TILE, 0);
    lv_obj_set_style_clip_corner(art, true, 0);
    lv_obj_set_style_bg_opa(art, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(art, lv_color_hex(a->color), 0);
    lv_obj_set_style_bg_grad_color(art, lv_color_darken(lv_color_hex(a->color), 90), 0);
    lv_obj_set_style_bg_grad_dir(art, LV_GRAD_DIR_VER, 0);
    lv_obj_remove_flag(art, LV_OBJ_FLAG_CLICKABLE);
    if (c) {
        lv_obj_t *im = lv_image_create(art);
        lv_image_set_src(im, c);
        lv_obj_center(im);
    } else {
        lv_obj_center(icon_img(art, a->icon, 44, 0xffffff));
    }
    return art;
}

static void on_launch(lv_event_t *e) { apps_launch(lv_event_get_user_data(e)); }

/* ------------------------------------------------------------- tabs --- */

static void tab_apps(lv_event_t *e) { ui_show_drawer(); }
static void tab_games(lv_event_t *e) { ui_show_games(); }

/* Apps | Games, at the top right of the library's two screens */
void library_tabs(lv_obj_t *scr, bool games)
{
    lv_obj_t *seg = box(scr);
    lv_obj_set_size(seg, LV_SIZE_CONTENT, 48);
    lv_obj_set_style_radius(seg, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(seg, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(seg, lv_color_hex(C_SURFACE), 0);
    lv_obj_set_style_border_width(seg, 1, 0);
    lv_obj_set_style_border_color(seg, lv_color_hex(C_BORDER), 0);
    lv_obj_set_style_pad_all(seg, 4, 0);
    lv_obj_set_style_pad_column(seg, 4, 0);
    lv_obj_set_flex_flow(seg, LV_FLEX_FLOW_ROW);
    lv_obj_align(seg, LV_ALIGN_TOP_RIGHT, -MARGIN, 20);
    lv_obj_t *a = pill_icon_button(seg, "layout-grid", "Apps", games ? C_SURFACE : C_ACCENT, tab_apps, NULL);
    lv_obj_t *g = pill_icon_button(seg, "gamepad-2", "Games", games ? C_ACCENT : C_SURFACE, tab_games, NULL);
    lv_obj_set_style_pad_ver(a, 8, 0);
    lv_obj_set_style_pad_ver(g, 8, 0);
}

/* ------------------------------------------------------ Recent apps --- */

static lv_obj_t *rc_scr, *rc_row, *rc_empty;

static void rc_back(lv_event_t *e) { ui_show_start(); }

static void rc_clear(lv_event_t *e)
{
    apps_recent_clear();
    ui_show_recents();
}

void ui_show_recents(void)
{
    if (!rc_scr) {
        rc_scr = theme_screen();
        lv_obj_t *c = subscreen(rc_scr, "Recent", rc_back);
        lv_obj_t *clr = pill_icon_button(rc_scr, "x", "Clear", C_SURFACE_HI, rc_clear, NULL);
        lv_obj_align(clr, LV_ALIGN_TOP_RIGHT, -MARGIN, 22);
        rc_row = box(c);
        lv_obj_set_size(rc_row, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(rc_row, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_style_pad_column(rc_row, 16, 0);
        lv_obj_set_style_pad_row(rc_row, 16, 0);
        rc_empty = label(c, F_BODY, C_MUTED, "Nothing opened yet. Home twice brings you here.");
    }
    lv_obj_clean(rc_row);
    capp_t *r[8];
    int n = apps_recent(r, 8);
    for (int i = 0; i < n; i++) {
        lv_obj_t *k = box(rc_row);
        lv_obj_set_size(k, COVER_W, COVER_H + 52);
        make_pressable(k);
        lv_obj_add_event_cb(k, on_launch, LV_EVENT_CLICKED, r[i]);
        card_art(k, r[i], COVER_W, COVER_H);
        lv_obj_t *nm = label(k, F_LABEL, C_TEXT, r[i]->name);
        lv_obj_align(nm, LV_ALIGN_TOP_LEFT, 4, COVER_H + 12);
    }
    if (n) lv_obj_add_flag(rc_empty, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(rc_empty, LV_OBJ_FLAG_HIDDEN);
    if (lv_screen_active() != rc_scr) lv_screen_load_anim(rc_scr, LV_SCR_LOAD_ANIM_FADE_IN, app_anim_ms(150), 0, false);
}

/* ------------------------------------------------------------- Games --- */

static lv_obj_t *gm_scr, *gm_list, *gm_more;

static void gm_back(lv_event_t *e) { ui_show_start(); }
static void gm_browse(lv_event_t *e) { ui_show_store_games(); }

static void game_card(lv_obj_t *parent, capp_t *a)
{
    lv_obj_t *k = box(parent);
    lv_obj_set_size(k, COVER_W, COVER_H + 108);
    lv_obj_set_style_radius(k, R_TILE, 0);
    lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(k, lv_color_hex(C_SURFACE), 0);
    lv_obj_set_style_border_width(k, 1, 0);
    lv_obj_set_style_border_color(k, lv_color_hex(C_BORDER), 0);
    make_pressable(k);
    lv_obj_add_event_cb(k, on_launch, LV_EVENT_CLICKED, a);
    card_art(k, a, COVER_W, COVER_H);
    lv_obj_align(label(k, F_LABEL, C_TEXT, a->name), LV_ALIGN_TOP_LEFT, 14, COVER_H + 10);
    char v[32];
    snprintf(v, sizeof(v), a->version[0] ? "v%s" : "Game", a->version);
    lv_obj_align(label(k, F_SMALL, C_MUTED, v), LV_ALIGN_TOP_LEFT, 14, COVER_H + 40);
    lv_obj_t *play = pill_icon_button(k, "play", "Play", C_ACCENT, on_launch, a);
    lv_obj_set_style_pad_ver(play, 7, 0);
    lv_obj_align(play, LV_ALIGN_BOTTOM_RIGHT, -10, -10);
}

void ui_show_games(void)
{
    if (!gm_scr) {
        gm_scr = theme_screen();
        lv_obj_t *c = subscreen(gm_scr, "Games", gm_back);
        library_tabs(gm_scr, true);
        gm_list = box(c);
        lv_obj_set_size(gm_list, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(gm_list, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_style_pad_column(gm_list, 16, 0);
        lv_obj_set_style_pad_row(gm_list, 16, 0);
        gm_more = pill_icon_button(c, "shopping-bag", "More games in Slate Store", C_SURFACE_HI, gm_browse, NULL);
    }
    lv_obj_clean(gm_list);
    int n = 0;
    for (int i = 0; i < apps_count(); i++) {
        capp_t *a = apps_get(i);
        if (a->game) { game_card(gm_list, a); n++; }
    }
    if (!n) {
        lv_obj_t *e = box(gm_list);
        lv_obj_set_size(e, LV_PCT(100), 360);
        lv_obj_set_flex_flow(e, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(e, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(e, 14, 0);
        icon(e, "gamepad-2", 0x3d4fb8, 88);
        label(e, F_HEAD, C_TEXT, "No games yet");
        label(e, F_BODY, C_MUTED, "Games you install from Slate Store appear here.");
        pill_icon_button(e, "shopping-bag", "Browse Games", C_ACCENT, gm_browse, NULL);
    }
    if (n) lv_obj_remove_flag(gm_more, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(gm_more, LV_OBJ_FLAG_HIDDEN);
    if (lv_screen_active() != gm_scr) lv_screen_load_anim(gm_scr, LV_SCR_LOAD_ANIM_MOVE_LEFT, app_anim_ms(200), 0, false);
}

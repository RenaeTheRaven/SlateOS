/*
 * Touch calibration: four targets near the corners, each touched once; the
 * raw readings fix which raw axis is the screen's x (swap), and a scale and
 * offset for each.  The whole screen takes the touches while it runs, so a
 * calibration that is badly off can still be redone.  The new one is tried
 * at once and kept only if its "Keep" button is hit with it within 10 s --
 * otherwise the old one comes back by itself.
 *
 * The touch test draws a trail where the finger is, with the raw and the
 * mapped coordinates.
 */
#include "app.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define INSET 80
#define TRAIL 48

static lv_obj_t *scr, *catcher, *target, *msg, *keep_btn, *keep_lbl;
static int step, W, H;
static int raw[4][2];
static int last_raw[2];
static touch_cal_t old_cal, new_cal;
static bool old_from_file;
static lv_timer_t *countdown;
static int countdown_left, idle_secs;

static void target_at(int i)
{
    int x = (i == 1 || i == 2) ? W - INSET : INSET;
    int y = (i >= 2) ? H - INSET : INSET;
    lv_obj_set_pos(target, x - 30, y - 30);
    lv_obj_remove_flag(target, LV_OBJ_FLAG_HIDDEN);
}

static void finish(const char *text)
{
    if (countdown) { lv_timer_delete(countdown); countdown = NULL; }
    lv_obj_add_flag(keep_btn, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(target, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(msg, text);
    step = 99;   /* the next touch goes back */
}

static void revert(void)
{
    touch_set_cal(&app.touch, &old_cal);
    app.touch.cal_from_file = old_from_file;
}

static void tick(lv_timer_t *t)
{
    if (step == 4) {
        if (--countdown_left <= 0) {
            revert();
            finish("Not confirmed: the previous calibration is back.\nTouch anywhere to return.");
            return;
        }
        char b[48];
        snprintf(b, sizeof(b), LV_SYMBOL_OK "  Keep (%d)", countdown_left);
        lv_label_set_text(keep_lbl, b);
    } else if (step < 4 && ++idle_secs >= 30) {
        revert();
        finish("Nothing touched for 30 s: calibration cancelled.\nTouch anywhere to return.");
    }
}

static bool compute(void)
{
    int sx = W - 2 * INSET, sy = H - 2 * INSET;
    double vx_rx = fabs((double)(raw[1][0] + raw[2][0]) - (raw[0][0] + raw[3][0])) / 2.0;
    double vx_ry = fabs((double)(raw[1][1] + raw[2][1]) - (raw[0][1] + raw[3][1])) / 2.0;
    new_cal.swap_xy = vx_ry > vx_rx;
    double r[4][2];
    for (int i = 0; i < 4; i++) {
        r[i][0] = new_cal.swap_xy ? raw[i][1] : raw[i][0];
        r[i][1] = new_cal.swap_xy ? raw[i][0] : raw[i][1];
    }
    double left = (r[0][0] + r[3][0]) / 2, right = (r[1][0] + r[2][0]) / 2;
    double top = (r[0][1] + r[1][1]) / 2, bottom = (r[2][1] + r[3][1]) / 2;
    double rangex = new_cal.swap_xy ? app.touch.max_y - app.touch.min_y : app.touch.max_x - app.touch.min_x;
    double rangey = new_cal.swap_xy ? app.touch.max_x - app.touch.min_x : app.touch.max_y - app.touch.min_y;
    if (fabs(right - left) < rangex * 0.2 || fabs(bottom - top) < rangey * 0.2) return false;
    new_cal.ax = sx / (right - left);
    new_cal.bx = INSET - new_cal.ax * left;
    new_cal.ay = sy / (bottom - top);
    new_cal.by = INSET - new_cal.ay * top;
    return true;
}

static void on_keep(lv_event_t *e)
{
    if (step != 4) return;
    char b[200];
    if (touch_save_cal(&app.touch, &new_cal, app.cal_file) == 0) {
        app.touch.cal_from_file = true;
        snprintf(b, sizeof(b), "Calibration kept, saved to %s.\nTouch anywhere to return.", app.cal_file);
    } else {
        snprintf(b, sizeof(b), "Calibration kept for this session (could not write %s).\nTouch anywhere to return.",
                 app.cal_file);
    }
    printf("touch: calibration swap_xy=%d x=%.6f*raw%+.2f y=%.6f*raw%+.2f\n", new_cal.swap_xy, new_cal.ax,
           new_cal.bx, new_cal.ay, new_cal.by);
    finish(b);
    lv_event_stop_bubbling(e);
}

static void on_touch(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_PRESSED || c == LV_EVENT_PRESSING) {
        last_raw[0] = app.touch.raw_x;
        last_raw[1] = app.touch.raw_y;
        idle_secs = 0;
        return;
    }
    if (c != LV_EVENT_RELEASED) return;
    if (step == 99) { ui_show_settings(); return; }
    if (step >= 4) return;   /* waiting for Keep */
    raw[step][0] = last_raw[0];
    raw[step][1] = last_raw[1];
    step++;
    if (step < 4) {
        target_at(step);
        return;
    }
    lv_obj_add_flag(target, LV_OBJ_FLAG_HIDDEN);
    if (!compute()) {
        revert();
        step = 0;
        target_at(0);
        lv_label_set_text(msg, "Those points were too close together. Again: touch the centre of each target.");
        return;
    }
    touch_set_cal(&app.touch, &new_cal);
    countdown_left = 10;
    lv_label_set_text(msg, "The new calibration is on. Touch Keep with it to keep it;\n"
                           "if it is wrong, wait: the old one comes back in 10 s.");
    lv_label_set_text(keep_lbl, LV_SYMBOL_OK "  Keep (10)");
    lv_obj_remove_flag(keep_btn, LV_OBJ_FLAG_HIDDEN);
}

static void build(void)
{
    W = lv_display_get_horizontal_resolution(NULL);
    H = lv_display_get_vertical_resolution(NULL);
    scr = theme_screen();
    lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_NONE, 0);
    lv_obj_set_style_bg_color(scr, lv_color_hex(C_BG_BOTTOM), 0);
    catcher = box(scr);
    lv_obj_set_size(catcher, W, H);
    lv_obj_add_flag(catcher, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(catcher, on_touch, LV_EVENT_ALL, NULL);

    msg = label(scr, F_LABEL, C_TEXT, "");
    lv_obj_set_style_text_align(msg, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(msg, LV_ALIGN_CENTER, 0, -60);

    target = box(scr);
    lv_obj_set_size(target, 60, 60);
    lv_obj_set_style_radius(target, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(target, 3, 0);
    lv_obj_set_style_border_color(target, lv_color_hex(C_ACCENT), 0);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *bar = box(target);
        lv_obj_set_size(bar, i ? 2 : 40, i ? 40 : 2);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(bar, lv_color_hex(C_TEXT), 0);
        lv_obj_center(bar);
    }

    keep_btn = lv_button_create(scr);
    lv_obj_set_size(keep_btn, 240, 72);
    lv_obj_align(keep_btn, LV_ALIGN_CENTER, 0, 60);
    lv_obj_set_style_radius(keep_btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(keep_btn, lv_color_hex(C_GREEN), 0);
    keep_lbl = label(keep_btn, F_LABEL, C_TEXT, "");
    lv_obj_center(keep_lbl);
    lv_obj_add_event_cb(keep_btn, on_keep, LV_EVENT_CLICKED, NULL);
}

void ui_show_calibration(void)
{
    if (!app.have_touch) return;
    if (!scr) build();
    old_cal = app.touch.cal;
    old_from_file = app.touch.cal_from_file;
    step = 0;
    idle_secs = 0;
    lv_obj_add_flag(keep_btn, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(msg, "Touch the centre of each target, one after the other.\n"
                           "Four targets; nothing is changed until you keep the result.");
    target_at(0);
    if (!countdown) countdown = lv_timer_create(tick, 1000, NULL);
    lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_FADE_IN, app_anim_ms(150), 0, false);
}

/* --------------------------------------------------------- touch test --- */

static lv_obj_t *tscr, *tinfo, *dots[TRAIL];
static int dot_next;

static void test_touch(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    if (c != LV_EVENT_PRESSED && c != LV_EVENT_PRESSING) return;
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    lv_obj_t *d = dots[dot_next];
    dot_next = (dot_next + 1) % TRAIL;
    lv_obj_set_pos(d, p.x - 9, p.y - 9);
    lv_obj_remove_flag(d, LV_OBJ_FLAG_HIDDEN);
    char b[128];
    snprintf(b, sizeof(b), "raw %d, %d   screen %d, %d", app.touch.raw_x, app.touch.raw_y, (int)p.x, (int)p.y);
    lv_label_set_text(tinfo, b);
}

static void test_done(lv_event_t *e)
{
    for (int i = 0; i < TRAIL; i++) lv_obj_add_flag(dots[i], LV_OBJ_FLAG_HIDDEN);
    ui_show_settings();
}

void ui_show_touch_test(void)
{
    if (!tscr) {
        int w = lv_display_get_horizontal_resolution(NULL), h = lv_display_get_vertical_resolution(NULL);
        tscr = theme_screen();
        lv_obj_set_style_bg_grad_dir(tscr, LV_GRAD_DIR_NONE, 0);
        lv_obj_set_style_bg_color(tscr, lv_color_hex(C_BG_BOTTOM), 0);
        lv_obj_t *c = box(tscr);
        lv_obj_set_size(c, w, h);
        lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(c, test_touch, LV_EVENT_ALL, NULL);
        lv_obj_t *t = label(tscr, F_LABEL, C_MUTED, "Draw with a finger: the dots should follow it exactly");
        lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 28);
        tinfo = label(tscr, F_BODY, C_TEXT, "");
        lv_obj_align(tinfo, LV_ALIGN_TOP_MID, 0, 64);
        for (int i = 0; i < TRAIL; i++) {
            dots[i] = box(tscr);
            lv_obj_set_size(dots[i], 18, 18);
            lv_obj_set_style_radius(dots[i], LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_opa(dots[i], LV_OPA_COVER, 0);
            lv_obj_set_style_bg_color(dots[i], lv_color_hex(i % 2 ? C_TEAL : C_ACCENT), 0);
            lv_obj_add_flag(dots[i], LV_OBJ_FLAG_HIDDEN);
        }
        lv_obj_t *b = pill_button(tscr, LV_SYMBOL_OK "  Done", C_ACCENT, test_done, NULL);
        lv_obj_align(b, LV_ALIGN_TOP_RIGHT, -MARGIN, 20);
    }
    lv_screen_load_anim(tscr, LV_SCR_LOAD_ANIM_FADE_IN, app_anim_ms(150), 0, false);
}

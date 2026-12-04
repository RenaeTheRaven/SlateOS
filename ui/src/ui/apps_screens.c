/* The built-in apps behind the live tiles: Clock, Calendar, Weather, Music,
 * */
#include "app.h"
#include "ui/live.h"
#include "ui/stats.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

static void back(lv_event_t *e) { ui_show_start(); }

static void show(lv_obj_t *s) { lv_screen_load_anim(s, LV_SCR_LOAD_ANIM_MOVE_LEFT, app_anim_ms(200), 0, false); }

static void set_text(lv_obj_t *l, const char *s)
{
    if (strcmp(lv_label_get_text(l), s)) lv_label_set_text(l, s);
}

/* -------------------------------------------------------------- clock --- */

static lv_obj_t *ck_scr, *ck_time, *ck_date, *ck_up;
static lv_timer_t *ck_timer;

static void ck_tick(lv_timer_t *t)
{
    if (lv_screen_active() != ck_scr) { lv_timer_pause(t); return; }
    char b[64];
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    bool set = tm.tm_year + 1900 >= 2024;
    if (set) strftime(b, sizeof(b), "%H:%M:%S", &tm); else snprintf(b, sizeof(b), "--:--:--");
    set_text(ck_time, b);
    if (set) strftime(b, sizeof(b), "%A, %e %B %Y", &tm); else snprintf(b, sizeof(b), "The clock is not set");
    set_text(ck_date, b);
    char up[32];
    fmt_uptime(stats.uptime, up, sizeof(up));
    snprintf(b, sizeof(b), "Linux up for %s", up);
    set_text(ck_up, b);
}

void ui_show_clock(void)
{
    if (!ck_scr) {
        ck_scr = theme_screen();
        subscreen(ck_scr, "Clock", back);
        ck_time = label(ck_scr, F_HUGE, C_TEXT, "");
        lv_obj_align(ck_time, LV_ALIGN_CENTER, 0, -50);
        ck_date = label(ck_scr, F_TITLE, C_MUTED, "");
        lv_obj_align(ck_date, LV_ALIGN_CENTER, 0, 10);
        ck_up = label(ck_scr, F_BODY, C_DIM, "");
        lv_obj_align(ck_up, LV_ALIGN_CENTER, 0, 60);
        ck_timer = lv_timer_create(ck_tick, 1000, NULL);
    }
    show(ck_scr);
    /* filled now; the timer (which pauses itself once the screen is left)
     * goes on from here -- resumed after, as the screen becomes active only
     * when its load animation is under way */
    ck_tick(ck_timer);
    lv_timer_resume(ck_timer);
}

/* ----------------------------------------------------------- calendar --- */

static lv_obj_t *cal_scr, *cal;

void ui_show_calendar(void)
{
    if (!cal_scr) {
        cal_scr = theme_screen();
        lv_obj_t *c = subscreen(cal_scr, "Calendar", back);
        lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        cal = lv_calendar_create(c);
        lv_obj_set_size(cal, 620, 520);
        lv_obj_set_style_bg_color(cal, lv_color_hex(C_SURFACE), 0);
        lv_obj_set_style_border_width(cal, 1, 0);
        lv_obj_set_style_border_color(cal, lv_color_hex(C_BORDER), 0);
        lv_obj_set_style_radius(cal, R_TILE, 0);
        lv_obj_set_style_text_font(cal, F_LABEL, 0);
        lv_calendar_header_arrow_create(cal);
        lv_obj_t *n = label(c, F_SMALL, C_MUTED, "No calendar accounts yet: the month, and today.");
        (void)n;
    }
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    if (tm.tm_year + 1900 >= 2024) {
        lv_calendar_set_today_date(cal, tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
        lv_calendar_set_showed_date(cal, tm.tm_year + 1900, tm.tm_mon + 1);
    }
    show(cal_scr);
}

/* Weather: weather_ui.c */

/* -------------------------------------------------------------- music --- */

static lv_obj_t *mu_scr, *mu_list, *mu_vol, *mu_vol_val, *mu_now;
static lv_timer_t *mu_timer;
static unsigned mu_seq = ~0u;

static void mu_play(lv_event_t *e) { music_play((int)(intptr_t)lv_event_get_user_data(e)); }
static void mu_stop(lv_event_t *e) { music_stop(); }
static void mu_chime(lv_event_t *e) { sound_play_chime(); }

static void mu_volume(lv_event_t *e)
{
    int v = lv_slider_get_value(mu_vol);
    char b[16];
    snprintf(b, sizeof(b), "%d%%", v);
    lv_label_set_text(mu_vol_val, b);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED || !lv_slider_is_dragged(mu_vol)) sound_volume_set(v);
}

static void mu_fill(void)
{
    lv_obj_clean(mu_list);
    if (!music.n) {
        label(mu_list, F_BODY, C_MUTED, "No music yet: WAV files in /root/Music appear here.");
        return;
    }
    for (int i = 0; i < music.n; i++) {
        lv_obj_t *r = box(mu_list);
        lv_obj_set_size(r, LV_PCT(100), 56);
        lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_radius(r, 8, 0);
        lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(r, lv_color_hex(i == music.playing ? 0x5a1d3c : C_SURFACE_2), 0);
        lv_obj_set_style_pad_hor(r, 16, 0);
        lv_obj_add_event_cb(r, mu_play, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *l = label(r, F_LABEL, C_TEXT, music.title[i]);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
        if (i == music.playing) lv_obj_align(label(r, F_BODY, C_ROSE, LV_SYMBOL_PLAY), LV_ALIGN_RIGHT_MID, 0, 0);
    }
}

static void mu_update(lv_timer_t *t)
{
    if (lv_screen_active() != mu_scr) { lv_timer_pause(t); return; }
    int v = sound_volume_get();
    if (v >= 0 && !lv_slider_is_dragged(mu_vol) && lv_slider_get_value(mu_vol) != v) {
        lv_slider_set_value(mu_vol, v, LV_ANIM_OFF);
        char b[16];
        snprintf(b, sizeof(b), "%d%%", v);
        lv_label_set_text(mu_vol_val, b);
    }
    if (mu_seq == music.seq) return;
    mu_seq = music.seq;
    char b[96];
    if (music.playing >= 0) snprintf(b, sizeof(b), LV_SYMBOL_PLAY "  %s", music.title[music.playing]);
    else snprintf(b, sizeof(b), "Nothing playing");
    set_text(mu_now, b);
    mu_fill();
}

void ui_show_music(void)
{
    if (!mu_scr) {
        mu_scr = theme_screen();
        lv_obj_t *c = subscreen(mu_scr, "Music", back);
        lv_obj_t *k = card(c, "NOW PLAYING");
        mu_now = label(k, F_TITLE, C_TEXT, "Nothing playing");
        lv_obj_t *r = box(k);
        lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(r, 16, 0);
        pill_button(r, LV_SYMBOL_STOP "  Stop", C_SURFACE_HI, mu_stop, NULL);
        pill_button(r, LV_SYMBOL_BELL "  Chime", C_ROSE, mu_chime, NULL);
        label(r, F_LABEL, C_TEXT, LV_SYMBOL_VOLUME_MAX);
        mu_vol = lv_slider_create(r);
        lv_obj_set_size(mu_vol, 380, 12);
        lv_slider_set_range(mu_vol, 0, 100);
        lv_obj_set_style_pad_all(mu_vol, 9, LV_PART_KNOB);
        lv_obj_set_ext_click_area(mu_vol, 22);
        lv_obj_add_event_cb(mu_vol, mu_volume, LV_EVENT_VALUE_CHANGED, NULL);
        lv_obj_add_event_cb(mu_vol, mu_volume, LV_EVENT_RELEASED, NULL);
        mu_vol_val = label(r, F_LABEL, C_TEXT, "--");
        lv_obj_t *l = card(c, "LIBRARY");
        mu_list = box(l);
        lv_obj_set_size(mu_list, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(mu_list, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(mu_list, 8, 0);
        mu_timer = lv_timer_create(mu_update, 500, NULL);
    }
    music_scan();
    mu_seq = ~0u;
    show(mu_scr);
    /* its first update comes from the timer: called now, before the screen
     * is active, it would pause itself */
    lv_timer_resume(mu_timer);
}

/* AURA: aura_ui.c */

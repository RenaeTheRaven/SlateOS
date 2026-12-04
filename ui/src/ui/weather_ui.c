/*
 * The Weather app (weather.c has the data): now, the next 24 hours, 7 days;
 * and the place -- searched by town, suburb or postcode, every match shown
 * with its state and country, or coordinates typed in.
 */
#include "app.h"
#include "ui/live.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static lv_obj_t *scr, *place_l, *temp_l, *cond_l, *detail_l, *msg_l, *hours_row, *days_box;
static lv_timer_t *timer;
static unsigned seen = ~0u;

static void set(lv_obj_t *l, const char *s) { if (strcmp(lv_label_get_text(l), s)) lv_label_set_text(l, s); }

static const char *day_name(const char *date, int i)
{
    if (i == 0) return "Today";
    if (i == 1) return "Tomorrow";
    struct tm tm = {0};
    if (sscanf(date, "%d-%d-%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday) != 3) return date;
    tm.tm_year -= 1900;
    tm.tm_mon -= 1;
    tm.tm_hour = 12;
    mktime(&tm);
    static const char *const n[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    return n[tm.tm_wday];
}

static void fill(void)
{
    char b[200];
    if (weather.configured) { weather_place_label(&weather, b, sizeof(b)); set(place_l, b); }
    else set(place_l, "No place yet: tap Change place");
    if (!weather.have) {
        set(temp_l, "--");
        set(cond_l, "");
        set(detail_l, weather.busy ? "Fetching the forecast..." : weather.configured ? "No forecast yet." : "");
    } else {
        snprintf(b, sizeof(b), "%.0f°", weather.temp);
        set(temp_l, b);
        set(cond_l, weather_text(weather.code));
        struct tm tm;
        localtime_r(&weather.updated, &tm);
        char at[16];
        strftime(at, sizeof(at), "%H:%M", &tm);
        snprintf(b, sizeof(b), "Feels like %.0f°.  Humidity %d%%.  Wind %.0f km/h.  Today %.0f° to %.0f°.  Updated %s.",
                 weather.feels, weather.humidity, weather.wind, weather.tmin, weather.tmax, at);
        set(detail_l, b);
    }
    set(msg_l, weather.error[0] ? weather.error : "");

    lv_obj_clean(hours_row);
    for (int i = 0; i < weather.nhours; i++) {
        lv_obj_t *c = box(hours_row);
        lv_obj_set_size(c, 72, 104);
        lv_obj_set_style_radius(c, R_SMALL, 0);
        lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(c, lv_color_hex(C_SURFACE_HI), 0);
        lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(c, 4, 0);
        label(c, F_SMALL, C_MUTED, i ? weather.hours[i].time : "Now");
        snprintf(b, sizeof(b), "%.0f°", weather.hours[i].temp);
        label(c, F_LABEL, C_TEXT, b);
        if (weather.hours[i].pop >= 0) snprintf(b, sizeof(b), "%d%%", weather.hours[i].pop); else b[0] = 0;
        label(c, F_SMALL, weather.hours[i].pop >= 40 ? 0x6cb8ff : C_DIM, b);
    }
    if (!weather.nhours) label(hours_row, F_SMALL, C_DIM, "-");

    lv_obj_clean(days_box);
    for (int i = 0; i < weather.ndays; i++) {
        lv_obj_t *r = box(days_box);
        lv_obj_set_size(r, LV_PCT(100), 40);
        lv_obj_align(label(r, F_BODY, C_TEXT, day_name(weather.days[i].date, i)), LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_align(label(r, F_BODY, C_MUTED, weather_text(weather.days[i].code)), LV_ALIGN_LEFT_MID, 180, 0);
        if (weather.days[i].pop >= 0) {
            snprintf(b, sizeof(b), "Rain %d%%%s", weather.days[i].pop, weather.days[i].rain >= 0.5 ? "" : "");
            if (weather.days[i].rain >= 0.5) snprintf(b + strlen(b), sizeof(b) - strlen(b), ", %.0f mm", weather.days[i].rain);
            lv_obj_align(label(r, F_BODY, weather.days[i].pop >= 40 ? 0x6cb8ff : C_DIM, b), LV_ALIGN_LEFT_MID, 420, 0);
        }
        snprintf(b, sizeof(b), "%.0f°  /  %.0f°", weather.days[i].tmax, weather.days[i].tmin);
        lv_obj_align(label(r, F_BODY, C_TEXT, b), LV_ALIGN_RIGHT_MID, 0, 0);
    }
}

static void tick(lv_timer_t *t)
{
    if (lv_screen_active() != scr) return;
    if (seen != weather.seq) { seen = weather.seq; fill(); }
}

/* -------------------------------------------------------------- search --- */

static lv_obj_t *panel, *ta, *lat_ta, *lon_ta, *results, *s_msg, *kb, *coords;
static wplace_t found[WX_RESULTS];
static int nfound;

static void panel_close(void)
{
    if (panel) lv_obj_delete(panel);
    panel = NULL;
    ta = lat_ta = lon_ta = results = s_msg = kb = coords = NULL;
}

static void on_pick(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= nfound) return;
    weather_choose(&found[i]);
    panel_close();
    seen = ~0u;
}

static void searched(const wplace_t *r, int n, const char *err, void *u)
{
    if (!panel) return;
    nfound = n < WX_RESULTS ? n : WX_RESULTS;
    for (int i = 0; i < nfound; i++) found[i] = r[i];
    lv_obj_clean(results);
    lv_label_set_text(s_msg, err ? err : nfound > 1 ? "Which one?" : "");
    for (int i = 0; i < nfound; i++) {
        lv_obj_t *row = box(results);
        lv_obj_set_size(row, LV_PCT(100), 58);
        make_pressable(row);
        lv_obj_set_style_radius(row, R_SMALL, 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(C_SURFACE), 0);
        lv_obj_set_style_pad_hor(row, 16, 0);
        lv_obj_add_event_cb(row, on_pick, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_align(label(row, F_LABEL, C_TEXT, found[i].name), LV_ALIGN_TOP_LEFT, 0, 6);
        char b[200];
        snprintf(b, sizeof(b), "%s%s%s%s%s   %.3f, %.3f", found[i].admin2[0] ? found[i].admin2 : "",
                 found[i].admin2[0] && found[i].admin1[0] ? ", " : "", found[i].admin1,
                 found[i].country[0] ? ", " : "", found[i].country, found[i].lat, found[i].lon);
        lv_obj_align(label(row, F_SMALL, C_MUTED, b), LV_ALIGN_BOTTOM_LEFT, 0, -6);
    }
}

static void do_search(lv_event_t *e)
{
    if (!panel) return;
    const char *q = coords && !lv_obj_has_flag(coords, LV_OBJ_FLAG_HIDDEN) ? NULL : lv_textarea_get_text(ta);
    char b[100];
    if (!q) {
        snprintf(b, sizeof(b), "%s, %s", lv_textarea_get_text(lat_ta), lv_textarea_get_text(lon_ta));
        q = b;
    }
    if (!*q) return;
    lv_label_set_text(s_msg, "Searching...");
    lv_obj_clean(results);
    weather_search(q, searched, NULL);
}

static void on_kb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_READY) do_search(e);
    else panel_close();
}

static void on_close(lv_event_t *e) { panel_close(); }

static void on_focus(lv_event_t *e) { if (kb) lv_keyboard_set_textarea(kb, lv_event_get_target_obj(e)); }

static void on_coords(lv_event_t *e)
{
    bool show = lv_obj_has_flag(coords, LV_OBJ_FLAG_HIDDEN);
    if (show) { lv_obj_remove_flag(coords, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(ta, LV_OBJ_FLAG_HIDDEN); lv_keyboard_set_textarea(kb, lat_ta); }
    else { lv_obj_add_flag(coords, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(ta, LV_OBJ_FLAG_HIDDEN); lv_keyboard_set_textarea(kb, ta); }
}

static lv_obj_t *field(lv_obj_t *p, const char *ph, int w)
{
    lv_obj_t *t = lv_textarea_create(p);
    lv_textarea_set_one_line(t, true);
    lv_textarea_set_placeholder_text(t, ph);
    lv_obj_set_width(t, w);
    lv_obj_set_style_bg_color(t, lv_color_hex(C_SURFACE_HI), 0);
    lv_obj_set_style_text_color(t, lv_color_hex(C_TEXT), 0);
    lv_obj_set_style_border_color(t, lv_color_hex(C_BORDER_HI), 0);
    lv_obj_add_event_cb(t, on_focus, LV_EVENT_FOCUSED, NULL);
    return t;
}

static void on_change(lv_event_t *e)
{
    panel_close();
    panel = box(lv_layer_top());
    lv_obj_set_size(panel, LV_PCT(100), LV_PCT(100));
    lv_obj_add_flag(panel, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(panel, lv_color_hex(0), 0);
    lv_obj_t *t = label(panel, F_TITLE, C_TEXT, "Which place?");
    lv_obj_set_pos(t, MARGIN, 20);
    lv_obj_t *x = pill_button(panel, "Cancel", C_SURFACE_HI, on_close, NULL);
    lv_obj_align(x, LV_ALIGN_TOP_RIGHT, -MARGIN, 16);
    lv_obj_t *cb = pill_button(panel, "Coordinates", C_SURFACE_HI, on_coords, NULL);
    lv_obj_align_to(cb, x, LV_ALIGN_OUT_LEFT_MID, -10, 0);
    ta = field(panel, "Town, suburb or postcode, e.g. Hobart or 7000", 820);
    lv_obj_set_pos(ta, MARGIN, 76);
    lv_obj_t *go = pill_icon_button(panel, "search", "", C_ACCENT, do_search, NULL);
    lv_obj_set_pos(go, MARGIN + 834, 74);
    coords = box(panel);
    lv_obj_set_size(coords, 820, LV_SIZE_CONTENT);
    lv_obj_set_pos(coords, MARGIN, 76);
    lv_obj_set_flex_flow(coords, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(coords, 12, 0);
    lat_ta = field(coords, "Latitude, e.g. -33.868", 400);
    lon_ta = field(coords, "Longitude, e.g. 151.209", 400);
    lv_obj_add_flag(coords, LV_OBJ_FLAG_HIDDEN);
    s_msg = label(panel, F_SMALL, C_MUTED, "Names go to Open-Meteo; postcodes to OpenStreetMap. Only the place's coordinates are kept.");
    lv_obj_set_pos(s_msg, MARGIN, 130);
    results = box(panel);
    lv_obj_set_size(results, 1024 - 2 * MARGIN, 300);
    lv_obj_set_pos(results, MARGIN, 156);
    lv_obj_set_flex_flow(results, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(results, 6, 0);
    lv_obj_set_scroll_dir(results, LV_DIR_VER);
    kb = lv_keyboard_create(panel);
    lv_obj_set_size(kb, LV_PCT(100), 300);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(kb, ta);
    lv_obj_add_event_cb(kb, on_kb, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(kb, on_kb, LV_EVENT_CANCEL, NULL);
    lv_obj_add_state(ta, LV_STATE_FOCUSED);
}

/* ctl.c (tests): the search panel with a query run */
void weather_ui_search(const char *q)
{
    ui_show_weather();
    on_change(NULL);
    lv_textarea_set_text(ta, q);
    do_search(NULL);
}
void weather_ui_pick(int i)
{
    if (!panel || i < 0 || i >= nfound) return;
    weather_choose(&found[i]);
    panel_close();
    seen = ~0u;
}

static void on_refresh(lv_event_t *e) { weather_refresh(); seen = ~0u; }
static void back(lv_event_t *e) { panel_close(); ui_show_start(); }

void ui_show_weather(void)
{
    if (!scr) {
        scr = theme_screen();
        lv_obj_t *c = subscreen(scr, "Weather", back);
        lv_obj_t *bt = box(scr);
        lv_obj_set_size(bt, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(bt, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(bt, 10, 0);
        lv_obj_align(bt, LV_ALIGN_TOP_RIGHT, -MARGIN, 22);
        pill_icon_button(bt, "refresh-cw", "Refresh", C_SURFACE_HI, on_refresh, NULL);
        pill_icon_button(bt, "search", "Change place", C_ACCENT, on_change, NULL);

        lv_obj_t *k = card(c, "NOW");
        place_l = label(k, F_BODY, C_MUTED, "");
        lv_obj_t *r = box(k);
        lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(r, 20, 0);
        temp_l = label(r, F_HUGE, C_TEXT, "--");
        cond_l = label(r, F_TITLE, C_TEXT, "");
        detail_l = label(k, F_BODY, C_MUTED, "");
        lv_obj_set_width(detail_l, LV_PCT(100));
        lv_label_set_long_mode(detail_l, LV_LABEL_LONG_WRAP);
        msg_l = label(k, F_SMALL, C_AMBER, "");

        k = card(c, "NEXT 24 HOURS  -  rain chance under each");
        hours_row = box(k);
        lv_obj_set_size(hours_row, LV_PCT(100), 112);
        lv_obj_set_flex_flow(hours_row, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(hours_row, 8, 0);
        lv_obj_set_scroll_dir(hours_row, LV_DIR_HOR);
        k = card(c, "7 DAYS");
        days_box = box(k);
        lv_obj_set_size(days_box, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(days_box, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(days_box, 2, 0);
        timer = lv_timer_create(tick, 500, NULL);
    }
    seen = ~0u;
    if (!weather.have || time(NULL) - weather.updated > 30 * 60) weather_refresh();
    if (lv_screen_active() != scr) lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_MOVE_LEFT, app_anim_ms(200), 0, false);
}

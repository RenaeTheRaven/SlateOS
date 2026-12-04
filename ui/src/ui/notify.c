/*
 * Notifications: what the system has to say, kept for the bell -- Wi-Fi
 * joining or leaving, the charger, a low battery, the Store's installs, a
 * screenshot.  The 24 newest, in RAM.  The bell's dot shows while there are
 * unread ones; opening the list reads them.
 */
#include "app.h"
#include "ui/stats.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#define MAX_N 24

typedef struct { char icon[24], title[64], text[128]; time_t when; } note_t;

static note_t notes[MAX_N];
static int nn, unread;
static lv_obj_t *panel, *list;

int notify_unread(void) { return unread; }

void ui_notify(const char *icon, const char *title, const char *text)
{
    if (nn == MAX_N) { memmove(&notes[0], &notes[1], (MAX_N - 1) * sizeof(note_t)); nn--; }
    note_t *n = &notes[nn++];
    snprintf(n->icon, sizeof(n->icon), "%s", icon ? icon : "info");
    snprintf(n->title, sizeof(n->title), "%s", title);
    snprintf(n->text, sizeof(n->text), "%s", text ? text : "");
    n->when = time(NULL);
    unread++;
    printf("notify: %s: %s\n", title, n->text);
}

static void close_panel(lv_event_t *e)
{
    if (panel) lv_obj_delete(panel);
    panel = NULL;
}

static void clear_all(lv_event_t *e)
{
    nn = unread = 0;
    close_panel(e);
}

static void fill(void)
{
    lv_obj_clean(list);
    if (!nn) {
        label(list, F_BODY, C_MUTED, "Nothing new.");
        return;
    }
    for (int i = nn - 1; i >= 0; i--) {
        note_t *n = &notes[i];
        lv_obj_t *r = box(list);
        lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_style_radius(r, R_SMALL, 0);
        lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(r, lv_color_hex(C_SURFACE), 0);
        lv_obj_set_style_border_width(r, 1, 0);
        lv_obj_set_style_border_color(r, lv_color_hex(C_BORDER), 0);
        lv_obj_set_style_pad_all(r, 14, 0);
        lv_obj_t *ic = icon_img(r, n->icon, 28, C_ACCENT_2);
        lv_obj_align(ic, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_t *t = label(r, F_BODY, C_TEXT, n->title);
        lv_obj_align(t, LV_ALIGN_TOP_LEFT, 42, 0);
        char when[16];
        struct tm tm;
        localtime_r(&n->when, &tm);
        strftime(when, sizeof(when), "%H:%M", &tm);
        lv_obj_align(label(r, F_SMALL, C_DIM, when), LV_ALIGN_TOP_RIGHT, 0, 2);
        if (n->text[0]) {
            lv_obj_t *x = label(r, F_SMALL, C_MUTED, n->text);
            lv_obj_set_width(x, 300);
            lv_label_set_long_mode(x, LV_LABEL_LONG_WRAP);
            lv_obj_align(x, LV_ALIGN_TOP_LEFT, 42, 24);
        }
    }
}

void ui_show_notifications(void)
{
    if (panel) { close_panel(NULL); return; }
    int w = lv_display_get_horizontal_resolution(NULL), h = lv_display_get_vertical_resolution(NULL);
    /* the backdrop closes it */
    panel = box(lv_layer_top());
    lv_obj_add_flag(panel, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(panel, w, h);
    lv_obj_add_event_cb(panel, close_panel, LV_EVENT_CLICKED, NULL);
    lv_obj_t *sheet = box(panel);
    lv_obj_add_flag(sheet, LV_OBJ_FLAG_CLICKABLE);     /* taps inside do not close it */
    lv_obj_set_size(sheet, 420, h - 24);
    lv_obj_align(sheet, LV_ALIGN_TOP_RIGHT, -12, 12);
    lv_obj_set_style_radius(sheet, R_TILE + 4, 0);
    lv_obj_set_style_bg_opa(sheet, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(sheet, lv_color_hex(0x05040a), 0);
    lv_obj_set_style_border_width(sheet, 1, 0);
    lv_obj_set_style_border_color(sheet, lv_color_hex(C_BORDER_HI), 0);
    lv_obj_set_style_pad_all(sheet, 18, 0);
    lv_obj_t *t = label(sheet, F_TITLE, C_TEXT, "Notifications");
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 4);
    lv_obj_t *c = pill_button(sheet, "Clear all", C_SURFACE_HI, clear_all, NULL);
    lv_obj_align(c, LV_ALIGN_TOP_RIGHT, 0, 0);
    list = lv_obj_create(sheet);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, LV_PCT(100), h - 24 - 36 - 70);
    lv_obj_set_pos(list, 0, 64);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list, 10, 0);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    fill();
    unread = 0;
}

/* What the system reports by itself: transitions seen in the stats. */
static void watch(lv_timer_t *t)
{
    static int last_ssid_set = -1, last_charger = -1, low_said;
    bool wl = stats.wifi_ssid[0] != 0;
    if (last_ssid_set >= 0 && wl != (bool)last_ssid_set) {
        char b[96];
        snprintf(b, sizeof(b), wl ? "Connected to %s" : "Disconnected", stats.wifi_ssid);
        ui_notify("wifi", "Wi-Fi", b);
    }
    if (stats.wifi_known) last_ssid_set = wl;
    if (stats.bat.present) {
        if (last_charger >= 0 && stats.bat.charger_online != (bool)last_charger)
            ui_notify("battery-charging", stats.bat.charger_online ? "Charging" : "Charger disconnected", NULL);
        last_charger = stats.bat.charger_online;
        if (!stats.bat.charger_online && stats.bat.capacity <= 15 && !low_said) {
            char b[64];
            snprintf(b, sizeof(b), "%d%% left: connect the charger", stats.bat.capacity);
            ui_notify("battery-low", "Battery low", b);
            low_said = 1;
        }
        if (stats.bat.capacity > 20) low_said = 0;
    }
}

void notify_start(void)
{
    lv_timer_create(watch, 2000, NULL);
}

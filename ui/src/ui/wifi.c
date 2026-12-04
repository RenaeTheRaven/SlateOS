/*
 * Wi-Fi through the image's own `wifi` command (scan, connect -- which also
 * remembers the network), so the UI and the console agree on what is known.
 * The password is typed on LVGL's keyboard and goes to `wifi connect` as an
 * argument, single-quoted.
 */
#include "app.h"
#include "sys/proc.h"
#include "ui/stats.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_NETS 24

typedef struct { char ssid[64]; int dbm; int mhz; char sec[16]; } net_t;

static lv_obj_t *scr, *status_lbl, *list, *scan_btn, *msg_lbl;
static net_t nets[MAX_NETS];
static int nnets;
static bool scanning, joining;
static lv_obj_t *pw_panel, *pw_ta, *pw_kb;
static char join_ssid[64];

static lv_obj_t *origin;
static void back(lv_event_t *e) { screen_back(origin); }

static void set_msg(const char *s) { lv_label_set_text(msg_lbl, s); }

/* 'it''s' for the shell */
static void quote(char *out, size_t len, const char *s)
{
    size_t n = 0;
    if (n < len) out[n++] = '\'';
    for (; *s && n + 5 < len; s++) {
        if (*s == '\'') { memcpy(out + n, "'\\''", 4); n += 4; }
        else out[n++] = *s;
    }
    if (n < len) out[n++] = '\'';
    out[n < len ? n : len - 1] = 0;
}

static void update_status(void)
{
    char b[160];
    const char *ip = "";
    for (int i = 0; i < stats.net.n; i++)
        if (stats.net.ifs[i].wireless) ip = stats.net.ifs[i].ipv4;
    if (stats.wifi_ssid[0])
        snprintf(b, sizeof(b), LV_SYMBOL_WIFI "  Connected to %s, %d dBm%s%s", stats.wifi_ssid, stats.wifi_dbm,
                 ip[0] ? ", " : "", ip);
    else
        snprintf(b, sizeof(b), LV_SYMBOL_WIFI "  Not connected");
    lv_label_set_text(status_lbl, b);
}

static void close_pw(void)
{
    if (pw_panel) lv_obj_delete(pw_panel);
    pw_panel = NULL;
}

static void joined(int status, const char *out, void *user)
{
    joining = false;
    char b[256];
    /* the last line `wifi` printed is the outcome */
    const char *last = out, *p = out;
    while ((p = strchr(p, '\n')) && p[1]) last = ++p;
    snprintf(b, sizeof(b), "%s: %.*s", status == 0 ? "Joined" : "Could not join", (int)strcspn(last, "\n"), last);
    set_msg(b);
    stats_sample();
    update_status();
}

static void join(const char *ssid, const char *pw)
{
    char q1[200], q2[300], cmd[560];
    quote(q1, sizeof(q1), ssid);
    if (pw && pw[0]) {
        quote(q2, sizeof(q2), pw);
        snprintf(cmd, sizeof(cmd), "wifi connect %s %s 2>&1", q1, q2);
    } else {
        snprintf(cmd, sizeof(cmd), "wifi connect %s 2>&1", q1);
    }
    if (proc_run(cmd, joined, NULL) == 0) {
        joining = true;
        char b[120];
        snprintf(b, sizeof(b), "Joining %s ...", ssid);
        set_msg(b);
    }
}

static void on_kb(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_READY) {
        char pw[128];
        snprintf(pw, sizeof(pw), "%s", lv_textarea_get_text(pw_ta));
        close_pw();
        join(join_ssid, pw);
    } else if (c == LV_EVENT_CANCEL) {
        close_pw();
    }
}

static void ask_password(const char *ssid)
{
    snprintf(join_ssid, sizeof(join_ssid), "%s", ssid);
    close_pw();
    pw_panel = box(lv_layer_top());
    lv_obj_add_flag(pw_panel, LV_OBJ_FLAG_CLICKABLE);    /* the backdrop takes stray touches */
    lv_obj_set_size(pw_panel, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(pw_panel, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(pw_panel, lv_color_hex(C_BG_BOTTOM), 0);
    char t[120];
    snprintf(t, sizeof(t), "Password for %s", ssid);
    lv_obj_t *tl = label(pw_panel, F_TITLE, C_TEXT, t);
    lv_obj_align(tl, LV_ALIGN_TOP_MID, 0, 60);
    pw_ta = lv_textarea_create(pw_panel);
    lv_textarea_set_one_line(pw_ta, true);
    lv_textarea_set_password_mode(pw_ta, true);
    lv_textarea_set_placeholder_text(pw_ta, "Password");
    lv_obj_set_width(pw_ta, 600);
    lv_obj_set_style_text_font(pw_ta, F_LABEL, 0);
    lv_obj_align(pw_ta, LV_ALIGN_TOP_MID, 0, 120);
    lv_obj_t *hint = label(pw_panel, F_SMALL, C_MUTED, "The keyboard's check mark joins, its keyboard key cancels");
    lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 190);
    pw_kb = lv_keyboard_create(pw_panel);
    lv_obj_set_size(pw_kb, LV_PCT(100), 330);
    lv_obj_align(pw_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_text_font(pw_kb, F_LABEL, 0);
    lv_keyboard_set_textarea(pw_kb, pw_ta);
    lv_obj_add_event_cb(pw_kb, on_kb, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(pw_kb, on_kb, LV_EVENT_CANCEL, NULL);
}

static void on_net(lv_event_t *e)
{
    if (joining) return;
    net_t *n = &nets[(int)(intptr_t)lv_event_get_user_data(e)];
    if (strstr(n->sec, "WPA") || strstr(n->sec, "WEP")) ask_password(n->ssid);
    else join(n->ssid, NULL);
}

static void fill_list(void)
{
    lv_obj_clean(list);
    if (!nnets) {
        label(list, F_BODY, C_MUTED, "No networks found.");
        return;
    }
    for (int i = 0; i < nnets; i++) {
        lv_obj_t *r = box(list);
        lv_obj_set_size(r, LV_PCT(100), 64);
        lv_obj_set_style_radius(r, R_SMALL, 0);
        lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(r, lv_color_hex(C_SURFACE_2), 0);
        lv_obj_set_style_pad_hor(r, 18, 0);
        make_pressable(r);
        lv_obj_add_flag(r, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
        lv_obj_add_event_cb(r, on_net, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        int bars = nets[i].dbm >= -55 ? 3 : nets[i].dbm >= -70 ? 2 : 1;
        lv_obj_t *l = label(r, F_LABEL, C_TEXT, nets[i].ssid);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
        char b[64];
        snprintf(b, sizeof(b), "%s   %s   %d dBm   %s", nets[i].sec, nets[i].mhz < 3000 ? "2.4 GHz" : nets[i].mhz < 5950 ? "5 GHz" : "6 GHz", nets[i].dbm,
                 bars == 3 ? "strong" : bars == 2 ? "good" : "weak");
        lv_obj_t *d = label(r, F_SMALL, C_MUTED, b);
        lv_obj_align(d, LV_ALIGN_RIGHT_MID, 0, 0);
    }
}

static void scanned(int status, const char *out, void *user)
{
    scanning = false;
    lv_obj_remove_state(scan_btn, LV_STATE_DISABLED);
    nnets = 0;
    const char *p = out;
    while (*p && nnets < MAX_NETS) {
        net_t n = {0};
        int used = 0;
        /* "  -39 dBm  2452 MHz  WPA2  ExampleNet" */
        if (sscanf(p, " %d dBm %d MHz %15s %n", &n.dbm, &n.mhz, n.sec, &used) == 3 && used > 0) {
            const char *s = p + used;
            int len = (int)strcspn(s, "\n");
            if (len > 0 && len < (int)sizeof(n.ssid)) {
                memcpy(n.ssid, s, len);
                n.ssid[len] = 0;
            }
            /* hidden networks, and names that are not text (iw escapes them
             * as \xNN), are not offered -- checked on this line only */
            if (n.ssid[0] && strcmp(n.ssid, "(hidden)") && !strstr(n.ssid, "\\x")) {
                /* the strongest of each name only */
                int dup = 0;
                for (int i = 0; i < nnets; i++) if (!strcmp(nets[i].ssid, n.ssid)) dup = 1;
                if (!dup) nets[nnets++] = n;
            }
        }
        const char *nl = strchr(p, '\n');
        if (!nl) break;
        p = nl + 1;
    }
    char b[80];
    snprintf(b, sizeof(b), status == 0 ? "%d networks" : "The scan failed (exit %d)", status == 0 ? nnets : status);
    set_msg(b);
    fill_list();
}

static void scan(void)
{
    if (scanning) return;
    if (proc_run("wifi scan 2>&1", scanned, NULL) == 0) {
        scanning = true;
        lv_obj_add_state(scan_btn, LV_STATE_DISABLED);
        set_msg("Scanning ...");
    }
}

static void on_scan(lv_event_t *e) { scan(); }

static void build(void)
{
    scr = theme_screen();
    lv_obj_t *c = subscreen(scr, "Wi-Fi", back);
    lv_obj_t *k = card(c, "STATUS");
    status_lbl = label(k, F_LABEL, C_TEXT, "");
    msg_lbl = label(k, F_SMALL, C_MUTED, "");
    lv_obj_set_width(msg_lbl, LV_PCT(100));
    lv_label_set_long_mode(msg_lbl, LV_LABEL_LONG_WRAP);
    scan_btn = pill_button(k, LV_SYMBOL_REFRESH "  Scan", C_VIOLET, on_scan, NULL);
    lv_obj_t *n = card(c, "NETWORKS IN RANGE");
    list = box(n);
    lv_obj_set_size(list, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list, 10, 0);
    label(list, F_BODY, C_MUTED, "Not scanned yet.");
}

void ui_show_wifi(void)
{
    bool first = !scr;
    if (!scr) build();
    screen_opened(&origin, scr);
    update_status();
    lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_MOVE_LEFT, app_anim_ms(220), 0, false);
    if (first) scan();
}

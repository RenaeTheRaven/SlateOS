/*
 * Settings, after the approved design: a sidebar of sections, the chosen
 * one's content beside it.  Every figure about the machine lives here
 * (System, Storage, Network), not on Start.
 */
#include "app.h"
#include "sys/admin.h"
#include "ui/apps.h"
#include "ui/aura.h"
#include "ui/stats.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef CASCADIA_VERSION
#define CASCADIA_VERSION "dev"
#endif

typedef enum { S_SYSTEM, S_DISPLAY, S_PERSONAL, S_SOUND, S_TOUCH, S_STORAGE, S_NETWORK, S_SECURITY, S_AURA, S_ABOUT, S_COUNT } sec_t;
static const char *const names[S_COUNT] = {"System", "Display", "Personalisation", "Sound", "Touch", "Storage", "Network", "Security", "AURA", "About"};
static const char *const icons_[S_COUNT] = {"cpu", "monitor", "brush", "volume-2", "hand", "hard-drive", "wifi", "shield-check", "sparkles", "info"};

static lv_obj_t *scr, *pane, *nav[S_COUNT], *bl_slider, *bl_val, *vol_slider, *vol_val, *cal_lbl;
static sec_t cur = S_SYSTEM;

static void back(lv_event_t *e) { ui_show_start(); }
static void on_unloaded(lv_event_t *e) { admin_lock(); }

static lv_obj_t *row(lv_obj_t *card_, const char *title, const char *sub)
{
    lv_obj_t *r = box(card_);
    lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *txt = box(r);
    lv_obj_set_size(txt, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(txt, LV_FLEX_FLOW_COLUMN);
    label(txt, F_LABEL, C_TEXT, title);
    if (sub) label(txt, F_SMALL, C_MUTED, sub);
    return r;
}

static lv_obj_t *slider(lv_obj_t *parent, int max, lv_event_cb_t cb)
{
    lv_obj_t *s = lv_slider_create(parent);
    lv_obj_set_size(s, LV_PCT(100), 12);
    lv_slider_set_range(s, 0, max);
    lv_obj_set_style_pad_all(s, 9, LV_PART_KNOB);
    lv_obj_set_ext_click_area(s, 22);
    lv_obj_add_event_cb(s, cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s, cb, LV_EVENT_RELEASED, NULL);
    return s;
}

static lv_obj_t *meter(lv_obj_t *parent, const char *title, long free_kb, long total_kb, uint32_t color)
{
    lv_obj_t *k = box(parent);
    lv_obj_set_size(k, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_radius(k, R_SMALL, 0);
    lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(k, lv_color_hex(C_SURFACE_2), 0);
    lv_obj_set_style_border_width(k, 1, 0);
    lv_obj_set_style_border_color(k, lv_color_hex(C_BORDER), 0);
    lv_obj_set_style_pad_all(k, 16, 0);
    lv_obj_set_style_pad_row(k, 10, 0);
    lv_obj_set_flex_flow(k, LV_FLEX_FLOW_COLUMN);
    lv_obj_t *r = box(k);
    lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
    label(r, F_BODY, C_TEXT, title);
    char b[64], f[24], t[24];
    fmt_mb(free_kb, f, sizeof(f));
    fmt_mb(total_kb, t, sizeof(t));
    snprintf(b, sizeof(b), "%s free of %s", f, t);
    lv_obj_align(label(r, F_BODY, C_MUTED, b), LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_t *bar = lv_bar_create(k);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(bar, LV_PCT(100), 14);
    lv_obj_set_style_bg_color(bar, lv_color_hex(0x1a1630), LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar, lv_color_hex(color), LV_PART_INDICATOR);
    if (total_kb > 0) lv_bar_set_value(bar, (int)((total_kb - free_kb) * 100 / total_kb), LV_ANIM_OFF);
    return k;
}

/* ------------------------------------------------------------ actions --- */

static void on_brightness(lv_event_t *e)
{
    int v = lv_slider_get_value(bl_slider);
    int set = sys_backlight_set(&app.backlight, v);
    char b[16];
    snprintf(b, sizeof(b), "%d%%", (set < 0 ? v : set) * 100 / (app.backlight.max ? app.backlight.max : 1));
    lv_label_set_text(bl_val, b);
}

static void on_volume(lv_event_t *e)
{
    int v = lv_slider_get_value(vol_slider);
    char b[16];
    snprintf(b, sizeof(b), "%d%%", v);
    lv_label_set_text(vol_val, b);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED || !lv_slider_is_dragged(vol_slider)) sound_volume_set(v);
}

static void on_chime(lv_event_t *e) { sound_play_chime(); }
static void on_cal(lv_event_t *e) { ui_show_calibration(); }
static void on_test(lv_event_t *e) { ui_show_touch_test(); }
static void on_exit(lv_event_t *e) { ui_confirm_exit(); }
static void on_power(lv_event_t *e) { ui_power_menu(); }
static void on_sysinfo(lv_event_t *e) { ui_show_sysinfo(); }
static void on_wifi(lv_event_t *e) { ui_show_wifi(); }
static void on_store(lv_event_t *e) { ui_show_store(); }
static void on_wallpaper(lv_event_t *e) { ui_show_wallpaper(); }

/* a flag file, on or off (the switch's state) */
static void flag(lv_event_t *e, const char *path)
{
    if (lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED)) {
        mkdir("/etc/cascadia-ui", 0755);
        FILE *f = fopen(path, "w");
        if (f) fclose(f);
    } else {
        unlink(path);
    }
}
static void on_aura(lv_event_t *e) { ui_show_aura(); }
static void on_voice(lv_event_t *e)
{
    aura_voice_set(lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED), aura_voice_volume());
}
static void on_voice_vol(lv_event_t *e) { aura_voice_set(aura_voice_on(), lv_slider_get_value(lv_event_get_target_obj(e))); }
static void on_voice_cache(lv_event_t *e)
{
    /* the cache is aura's; root empties it */
    DIR *d = opendir("/var/cache/aura");
    struct dirent *x;
    int n = 0;
    while (d && (x = readdir(d))) {
        if (x->d_name[0] == '.') continue;
        char p[300];
        snprintf(p, sizeof(p), "/var/cache/aura/%s", x->d_name);
        n += unlink(p) == 0;
    }
    if (d) closedir(d);
    char b[64];
    snprintf(b, sizeof(b), "Cleared %d cached answer%s", n, n == 1 ? "" : "s");
    ui_toast(b);
}
static void on_greeting(lv_event_t *e) { flag(e, "/etc/cascadia-ui/greeting"); }
static void on_diag(lv_event_t *e) { flag(e, "/etc/cascadia-ui/boot-diagnostic"); }
static void on_customise(lv_event_t *e) { ui_show_start(); start_set_editing(true); }
static void on_reset_start(lv_event_t *e) { start_reset(); ui_toast("Start is back to its default tiles"); }
static void on_overlay(lv_event_t *e) { overlay_set(lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED)); }
static void on_motion(lv_event_t *e) { app.reduce_motion = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED); }

/* ----------------------------------------------------- security --- */

static void show_section(sec_t s);
static void again(void *u) { show_section(S_SECURITY); }
static void change_pw(void *u) { admin_change_password(); }

static bool pidof_running(const char *comm)
{
    DIR *d = opendir("/proc");
    struct dirent *e;
    bool found = false;
    while (d && !found && (e = readdir(d))) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char p[64], c[32] = "";
        snprintf(p, sizeof(p), "/proc/%s/comm", e->d_name);
        FILE *f = fopen(p, "r");
        if (!f) continue;
        if (fgets(c, sizeof(c), f)) c[strcspn(c, "\n")] = 0;
        fclose(f);
        found = !strcmp(c, comm);
    }
    if (d) closedir(d);
    return found;
}
static void on_setpw(lv_event_t *e)
{
    if (admin_is_set()) admin_require("Changing the password", change_pw, NULL);
    else admin_require("Security", again, NULL);
}
static void on_unlock(lv_event_t *e) { admin_require("Developer settings", again, NULL); }
static void on_lock(lv_event_t *e) { admin_lock(); show_section(S_SECURITY); }

bool policy_admin_installs(void)
{
    FILE *f = fopen("/etc/slate/policy", "r");
    if (!f) return false;
    char line[64];
    bool admin = false;
    while (fgets(line, sizeof(line), f)) if (!strncmp(line, "install=admin", 13)) admin = true;
    fclose(f);
    return admin;
}

static void set_policy(void *u)
{
    bool admin = u != NULL;
    mkdir("/etc/slate", 0755);
    FILE *f = fopen("/etc/slate/policy.new", "w");
    if (f) {
        fprintf(f, "# Slate OS policy (Settings > Security)\ninstall=%s\n", admin ? "admin" : "anyone");
        if (fclose(f) == 0) rename("/etc/slate/policy.new", "/etc/slate/policy");
    }
    printf("policy: installs by %s\n", admin ? "administrators only" : "anyone");
    show_section(S_SECURITY);
}

static void on_policy(lv_event_t *e)
{
    bool want = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
    /* back as it was until the administrator says so */
    if (want) lv_obj_remove_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
    else lv_obj_add_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
    admin_require("Changing who installs apps", set_policy, want ? (void *)1 : NULL);
}

/* the keys ssh lets in: their comments */
static void ssh_keys(char *out, int len)
{
    out[0] = 0;
    FILE *f = fopen("/root/.ssh/authorized_keys", "r");
    if (!f) { snprintf(out, len, "none (/root/.ssh/authorized_keys)"); return; }
    char line[1024];
    int n = 0;
    while (fgets(line, sizeof(line), f)) {
        char type[32], key[700], comment[96] = "";
        if (line[0] == '#' || sscanf(line, "%31s %699s %95[^\n]", type, key, comment) < 2) continue;
        char l[160];
        snprintf(l, sizeof(l), "%s%s %s...%s", n ? "\n" : "", type, comment[0] ? comment : "(no comment)",
                 key + (strlen(key) > 8 ? strlen(key) - 8 : 0));
        strncat(out, l, len - strlen(out) - 1);
        n++;
    }
    fclose(f);
    if (!n) snprintf(out, len, "none");
}

/* --------------------------------------------- web restrictions --- */

/* what a web app may reach: the administrator's copy, else its package's */
static void web_conf(const capp_t *a, char *path, int len)
{
    snprintf(path, len, "/etc/slate/web/%s.conf", a->id);
    if (access(path, F_OK)) snprintf(path, len, "%s", a->web);
}

static void web_allow(const capp_t *a, char *out, int len)
{
    char p[256], line[1024];
    web_conf(a, p, sizeof(p));
    out[0] = 0;
    FILE *f = fopen(p, "r");
    while (f && fgets(line, sizeof(line), f))
        if (!strncmp(line, "allow=", 6)) { snprintf(out, len, "%s", line + 6); out[strcspn(out, "\n")] = 0; }
    if (f) fclose(f);
}

static lv_obj_t *wr_dim, *wr_ta, *wr_kb;
static capp_t *wr_app;

static void wr_close(void)
{
    if (wr_kb) { lv_obj_delete(wr_kb); wr_kb = NULL; }
    if (wr_dim) { lv_obj_delete(wr_dim); wr_dim = NULL; }
    wr_ta = NULL;
}

/* hosts: letters, digits, dots and dashes, separated by spaces */
static bool hosts_ok(const char *s)
{
    return strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.- ") == strlen(s);
}

static void wr_save(lv_event_t *e)
{
    char allow[1024];
    snprintf(allow, sizeof(allow), "%s", lv_textarea_get_text(wr_ta));
    for (char *p = allow; *p; p++) if (*p == '\n' || *p == ',') *p = ' ';
    if (!hosts_ok(allow)) { ui_toast("Hosts only: letters, digits, dots and dashes"); return; }
    /* the package's conf with the administrator's allow= in it */
    FILE *in = fopen(wr_app->web, "r");
    mkdir("/etc/slate", 0755);
    mkdir("/etc/slate/web", 0755);
    char path[128], tmp[136];
    snprintf(path, sizeof(path), "/etc/slate/web/%s.conf", wr_app->id);
    snprintf(tmp, sizeof(tmp), "%s.new", path);
    FILE *out = fopen(tmp, "w");
    if (!in || !out) { if (in) fclose(in); if (out) fclose(out); ui_toast("Could not save"); return; }
    fprintf(out, "# set by the administrator (Settings > Security > Web restrictions)\n");
    char line[1024];
    while (fgets(line, sizeof(line), in))
        if (strncmp(line, "allow=", 6) && line[0] != '#') fputs(line, out);
    fprintf(out, "allow=%s\n", allow);
    fclose(in);
    if (fclose(out) == 0 && rename(tmp, path) == 0) {
        printf("web: %s may reach: %s\n", wr_app->id, allow);
        ui_toast("Saved: it applies the next time the app opens");
    }
    wr_close();
    show_section(S_SECURITY);
}

static void wr_default(lv_event_t *e)
{
    char path[128];
    snprintf(path, sizeof(path), "/etc/slate/web/%s.conf", wr_app->id);
    unlink(path);
    ui_toast("Back to the app's own list");
    wr_close();
    show_section(S_SECURITY);
}

static void wr_cancel(lv_event_t *e) { wr_close(); }

static void wr_open(void *u)
{
    wr_app = u;
    char allow[1024];
    web_allow(wr_app, allow, sizeof(allow));
    for (char *p = allow; *p; p++) if (*p == ' ') *p = '\n';
    wr_dim = box(lv_layer_top());
    lv_obj_set_size(wr_dim, LV_PCT(100), LV_PCT(100));
    lv_obj_add_flag(wr_dim, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(wr_dim, LV_OPA_80, 0);
    lv_obj_set_style_bg_color(wr_dim, lv_color_hex(0), 0);
    lv_obj_t *c = card(wr_dim, NULL);
    lv_obj_set_width(c, 700);
    lv_obj_align(c, LV_ALIGN_TOP_MID, 0, 16);
    char b[160];
    snprintf(b, sizeof(b), "What %s may open", wr_app->name);
    label(c, F_HEAD, C_TEXT, b);
    label(c, F_SMALL, C_MUTED, "One host a line; each also allows its subdomains. Only https. Everything else is refused.");
    wr_ta = lv_textarea_create(c);
    lv_textarea_set_text(wr_ta, allow);
    lv_obj_set_size(wr_ta, LV_PCT(100), 190);
    lv_obj_set_style_bg_color(wr_ta, lv_color_hex(C_SURFACE_HI), 0);
    lv_obj_set_style_text_color(wr_ta, lv_color_hex(C_TEXT), 0);
    lv_obj_t *r = box(c);
    lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 10, 0);
    pill_button(r, "The app's own", C_SURFACE_HI, wr_default, NULL);
    pill_button(r, "Cancel", C_SURFACE_HI, wr_cancel, NULL);
    pill_icon_button(r, "circle-check", "Save", C_ACCENT, wr_save, NULL);
    wr_kb = lv_keyboard_create(lv_layer_top());
    lv_obj_set_size(wr_kb, LV_PCT(100), 300);
    lv_obj_align(wr_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(wr_kb, wr_ta);
}

static void on_web_edit(lv_event_t *e) { admin_require("Changing what a web app may open", wr_open, lv_event_get_user_data(e)); }

static void build_web(void)
{
    int n = 0;
    lv_obj_t *k = NULL;
    for (int i = 0; i < apps_count(); i++) {
        capp_t *a = apps_get(i);
        if (!a->web[0]) continue;
        if (!k) k = card(pane, "WEB RESTRICTIONS");
        char allow[1024], p[256], sub[300];
        web_allow(a, allow, sizeof(allow));
        web_conf(a, p, sizeof(p));
        snprintf(sub, sizeof(sub), "%s%s", strncmp(p, "/etc/slate/web/", 15) ? "" : "Set by the administrator: ", allow);
        lv_obj_t *r = row(k, a->name, sub);
        pill_icon_button(r, "lock", "Change", C_SURFACE_HI, on_web_edit, a);
        n++;
    }
    if (k) {
        lv_obj_t *l = label(k, F_SMALL, C_MUTED,
                            "A web app opens only https pages on these hosts: links elsewhere, new windows and downloads\n"
                            "are refused. Sign-ins are the site's own (Google's parental controls stay as they are).");
        lv_obj_set_width(l, LV_PCT(100));
    }
}

static void build_security(void)
{
    char b[512];
    bool set = admin_is_set(), open_ = admin_unlocked();
    lv_obj_t *k = card(pane, "ADMINISTRATOR"), *r;
    r = row(k, set ? "Administrator password: set" : "No administrator password yet",
            set ? "Kept only as a salted Argon2id hash; it also signs in on the console (user root)"
                : "Terminal, developer settings and these controls ask you to create one first");
    pill_icon_button(r, "key-round", set ? "Change" : "Set up", C_ACCENT, on_setpw, NULL);
    if (set) {
        r = row(k, open_ ? "Unlocked" : "Locked",
                open_ ? "Locks again when you leave Settings, press Home, or after 5 minutes untouched"
                      : "Privileged settings need the password");
        if (open_) pill_icon_button(r, "lock", "Lock now", C_SURFACE_HI, on_lock, NULL);
        else pill_icon_button(r, "lock-open", "Unlock", C_SURFACE_HI, on_unlock, NULL);
    }

    k = card(pane, "APPS");
    r = row(k, "Only administrators install apps", "Installing, updating and removing in Slate Store ask for the password");
    lv_obj_t *s = lv_switch_create(r);
    lv_obj_set_size(s, 64, 34);
    if (policy_admin_installs()) lv_obj_add_state(s, LV_STATE_CHECKED);
    lv_obj_add_event_cb(s, on_policy, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_t *l = label(k, F_SMALL, C_MUTED,
                        "Installed apps run as the user slate, never as root: they can draw, read the touchscreen\n"
                        "and play sound, and write only their own data folder. Nothing they do reaches the system.");
    lv_obj_set_width(l, LV_PCT(100));

    build_web();

    k = card(pane, "DEVELOPER");
    if (!open_) {
        r = row(k, "Developer settings", "ssh, its keys, and the console: for the administrator");
        pill_icon_button(r, "lock-open", "Unlock", C_SURFACE_HI, on_unlock, NULL);
    } else {
        r = row(k, "ssh", "dropbear on port 22 (USB and Wi-Fi), keys only: passwords are refused");
        label(r, F_BODY, pidof_running("dropbear") ? C_GREEN : C_MUTED, pidof_running("dropbear") ? "Running" : "Off");
        ssh_keys(b, sizeof(b));
        lv_obj_t *kl = label(k, F_SMALL, C_MUTED, b);
        lv_obj_set_width(kl, LV_PCT(100));
        lv_label_set_long_mode(kl, LV_LABEL_LONG_WRAP);
        label(k, F_SMALL, C_DIM, "Keys are added or removed over ssh or the USB console (docs/SECURITY.md).");
        r = row(k, "Diagnostic boot", "The console's output on the glass while starting, no splash (or hold Volume Up)");
        lv_obj_t *ds = lv_switch_create(r);
        lv_obj_set_size(ds, 64, 34);
        if (!access("/etc/cascadia-ui/boot-diagnostic", F_OK)) lv_obj_add_state(ds, LV_STATE_CHECKED);
        lv_obj_add_event_cb(ds, on_diag, LV_EVENT_VALUE_CHANGED, NULL);
        r = row(k, "Console", "A root shell on the glass, with the on-screen keyboard");
        pill_icon_button(r, "terminal", "Open", C_SURFACE_HI, on_exit, NULL);
    }

    k = card(pane, "IF THE PASSWORD IS FORGOTTEN");
    l = label(k, F_SMALL, C_MUTED,
              "From the computer the iPad is connected to: ssh with a developer key, or the USB console, then\n"
              "slate-admin reset --yes. Or start an image without saved state. docs/SECURITY.md has the steps.");
    lv_obj_set_width(l, LV_PCT(100));
}

static void update_cal_label(void)
{
    char b[200];
    if (!app.have_touch) snprintf(b, sizeof(b), "No touchscreen found");
    else if (app.touch.cal_from_file) snprintf(b, sizeof(b), "%s, calibrated (%s)", app.touch.name, app.cal_file);
    else snprintf(b, sizeof(b), "%s, the device's own ranges", app.touch.name);
    lv_label_set_text(cal_lbl, b);
}

static void on_reset_cal(lv_event_t *e)
{
    if (!app.have_touch) return;
    touch_cal_t c;
    touch_default_cal(&app.touch, &c);
    touch_set_cal(&app.touch, &c);
    app.touch.cal_from_file = false;
    unlink(app.cal_file);
    update_cal_label();
}

static lv_obj_t *sw(lv_obj_t *parent, bool on, lv_event_cb_t cb)
{
    lv_obj_t *s = lv_switch_create(parent);
    lv_obj_set_size(s, 64, 34);
    if (on) lv_obj_add_state(s, LV_STATE_CHECKED);
    lv_obj_add_event_cb(s, cb, LV_EVENT_VALUE_CHANGED, NULL);
    return s;
}

static lv_obj_t *buttons(lv_obj_t *parent)
{
    lv_obj_t *b = box(parent);
    lv_obj_set_size(b, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(b, 12, 0);
    lv_obj_set_style_pad_row(b, 12, 0);
    return b;
}

/* ------------------------------------------------------------ sections --- */

static void build_section(sec_t s)
{
    lv_obj_t *k, *r, *bt;
    char b[256];
    label(pane, F_TITLE, C_TEXT, s == S_SECURITY ? "Security & Administrator" : names[s]);
    switch (s) {
    case S_SECURITY: build_security(); break;
    case S_SYSTEM: {
        char model[64], kern[64], up[32];
        sys_model(model, sizeof(model));
        sys_kernel(kern, sizeof(kern));
        fmt_uptime(stats.uptime, up, sizeof(up));
        k = card(pane, "THIS DEVICE");
        snprintf(b, sizeof(b), "%s\n%s, up for %s\n%d cores, %d%% busy;  %ld of %ld MB of memory in use", model, kern, up,
                 stats.cpu.ncpu, stats.cpu.total_pct, (stats.mem.total_kb - stats.mem.avail_kb) / 1024,
                 stats.mem.total_kb / 1024);
        label(k, F_BODY, C_TEXT, b);
        pill_icon_button(k, "cpu", "System information", C_ACCENT, on_sysinfo, NULL);
        k = card(pane, "SESSION");
        r = row(k, "Exit to the console", "Also: Home pressed three times, or cascadia-ui-stop over ssh");
        pill_icon_button(r, "terminal", "Exit", C_SURFACE_HI, on_exit, NULL);
        r = row(k, "Power", "Restart to iOS, or power off");
        pill_icon_button(r, "power", "Power", C_RED, on_power, NULL);
        break;
    }
    case S_DISPLAY:
        k = card(pane, "BRIGHTNESS");
        if (app.backlight.present) {
            snprintf(b, sizeof(b), "%s, 0 to %d", app.backlight.name, app.backlight.max);
            r = row(k, "Brightness", b);
            bl_val = label(r, F_LABEL, C_TEXT, "--");
            bl_slider = slider(k, app.backlight.max, on_brightness);
            int v = sys_backlight_get(&app.backlight);
            if (v >= 0) {
                lv_slider_set_value(bl_slider, v, LV_ANIM_OFF);
                snprintf(b, sizeof(b), "%d%%", v * 100 / app.backlight.max);
                lv_label_set_text(bl_val, b);
            }
        } else {
            row(k, "Brightness", "No backlight in /sys/class/backlight");
        }
        k = card(pane, "SCREEN");
        snprintf(b, sizeof(b), "%dx%d, %s (%s), dark mode only, landscape", app.fb.width, app.fb.height,
                 fb_format_name(app.fb.format), app.fb.id);
        label(k, F_BODY, C_TEXT, b);
        break;
    case S_PERSONAL:
        k = card(pane, "START");
        row(k, "Tiles", "Long-press a tile on Start to move, resize or unpin it");
        bt = buttons(k);
        pill_icon_button(bt, "pin", "Customise", C_ACCENT, on_customise, NULL);
        pill_icon_button(bt, "refresh-cw", "Reset layout", C_SURFACE_HI, on_reset_start, NULL);
        k = card(pane, "WALLPAPER");
        snprintf(b, sizeof(b), "%s%s, dimmed %d%%; tiles %d%% opaque%s",
                 appearance.kind == WP_BLACK ? "Black" : appearance.kind == WP_DEFAULT ? "Slate OS (night sky)" : strrchr(appearance.path, '/') + 1,
                 appearance.kind == WP_IMAGE ? (appearance.mode == WM_FIT ? " (fit)" : appearance.mode == WM_CENTRE ? " (centre)" : " (fill)") : "",
                 appearance.dim, appearance.tile_opa, appearance.tile_color ? ", one colour" : "");
        r = row(k, "Wallpaper and tiles", b);
        pill_icon_button(r, "palette", "Change", C_ACCENT, on_wallpaper, NULL);
        k = card(pane, "INTERFACE");
        r = row(k, "Reduce motion", "No sliding between screens");
        sw(r, app.reduce_motion, on_motion);
        r = row(k, "Performance overlay", "Frames, frame time, memory, CPU and touch latency");
        sw(r, overlay_on(), on_overlay);
        break;
    case S_SOUND:
        k = card(pane, "VOLUME");
        r = row(k, "Volume", "ALSA Master");
        vol_val = label(r, F_LABEL, C_TEXT, "--");
        vol_slider = slider(k, 100, on_volume);
        if (sound_volume_get() >= 0) {
            lv_slider_set_value(vol_slider, sound_volume_get(), LV_ANIM_OFF);
            snprintf(b, sizeof(b), "%d%%", sound_volume_get());
            lv_label_set_text(vol_val, b);
        }
        r = row(k, "Test", "A short chime through the speaker or headphones");
        pill_icon_button(r, "play", "Play", C_ROSE, on_chime, NULL);
        break;
    case S_TOUCH:
        k = card(pane, "TOUCHSCREEN");
        cal_lbl = label(k, F_BODY, C_TEXT, "");
        update_cal_label();
        bt = buttons(k);
        pill_icon_button(bt, "hand", "Calibrate", C_ACCENT, on_cal, NULL);
        pill_icon_button(bt, "brush", "Test touch", C_TEAL, on_test, NULL);
        pill_icon_button(bt, "refresh-cw", "Reset", C_SURFACE_HI, on_reset_cal, NULL);
        break;
    case S_STORAGE: {
        k = card(pane, NULL);
        r = row(k, "Storage", NULL);
        lv_obj_t *tag = label(r, F_SMALL, C_TEXT, "RAM (not persistent)");
        lv_obj_set_style_border_width(tag, 1, 0);
        lv_obj_set_style_border_color(tag, lv_color_hex(C_MUTED), 0);
        lv_obj_set_style_radius(tag, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_pad_hor(tag, 12, 0);
        lv_obj_set_style_pad_ver(tag, 4, 0);
        meter(k, "Memory and the root filesystem", stats.mem.avail_kb, stats.mem.total_kb, C_ACCENT);
        long tf = 0, tt = 0;
        sys_df("/tmp", &tf, &tt);
        meter(k, "/tmp", tf, tt, C_TEAL);
        label(k, F_SMALL, C_MUTED, "Slate OS runs from RAM: apps, notes and settings last until the next boot.\n"
                                   "The iPad's flash is iOS's and is not touched.");
        r = row(k, "Manage apps", "Installed from Slate Store");
        pill_icon_button(r, "shopping-bag", "Open", C_SURFACE_HI, on_store, NULL);
        break;
    }
    case S_NETWORK: {
        k = card(pane, "CONNECTIONS");
        b[0] = 0;
        for (int i = 0; i < stats.net.n; i++) {
            const sys_if_t *f = &stats.net.ifs[i];
            if (!strcmp(f->name, "sit0")) continue;
            char l[96];
            snprintf(l, sizeof(l), "%s%s  %s%s%s", b[0] ? "\n" : "", f->name, f->up ? "up" : "down", f->ipv4[0] ? ", " : "", f->ipv4);
            strncat(b, l, sizeof(b) - strlen(b) - 1);
        }
        label(k, F_BODY, C_TEXT, b);
        if (stats.wifi_ssid[0]) {
            snprintf(b, sizeof(b), "Wi-Fi: %s, %d dBm", stats.wifi_ssid, stats.wifi_dbm);
            label(k, F_BODY, C_TEXT, b);
        }
        pill_icon_button(k, "wifi", "Wi-Fi networks", C_ACCENT, on_wifi, NULL);
        break;
    }
    case S_AURA:
        k = card(pane, "AT STARTUP");
        r = row(k, "Startup greeting", "AURA's ring and a good morning, afternoon or evening as Slate OS starts");
        sw(r, !access("/etc/cascadia-ui/greeting", F_OK), on_greeting);
        aura_voice_load();
        k = card(pane, "VOICE");
        r = row(k, "Spoken answers", aura_voice_cloud() ? "AURA's own voice (ElevenLabs), streamed and cached; text if it is unavailable"
                                                        : "ElevenLabs is not set up (ui/scripts/aura-keys.sh): AURA's recorded lines only");
        sw(r, aura_voice_on(), on_voice);
        r = row(k, "Voice volume", "AURA's answers and her recorded lines");
        lv_obj_t *vs = lv_slider_create(r);
        lv_slider_set_range(vs, 0, 100);
        lv_slider_set_value(vs, aura_voice_volume(), LV_ANIM_OFF);
        lv_obj_set_size(vs, 260, 12);
        lv_obj_set_style_pad_all(vs, 9, LV_PART_KNOB);
        lv_obj_set_ext_click_area(vs, 20);
        lv_obj_add_event_cb(vs, on_voice_vol, LV_EVENT_RELEASED, NULL);
        if (aura_voice_note()[0]) label(k, F_SMALL, C_AMBER, aura_voice_note());
        bt = buttons(k);
        pill_icon_button(bt, "trash-2", "Clear the voice cache", C_SURFACE_HI, on_voice_cache, NULL);
        k = card(pane, "ASSISTANT");
        r = row(k, "AURA v0.2", "Apps, brightness, volume, battery, time, sums, timers and alarms, on the iPad");
        pill_icon_button(r, "sparkles", "Open", C_ACCENT, on_aura, NULL);
        snprintf(b, sizeof(b), "Voice: %s.  Listening: %s.  Language model: %s.",
                 !access("/usr/share/slate/aura/voice/listen.wav", R_OK) ? "AURA's recorded lines" : "none in this image",
                 !access("/usr/local/bin/aura-listen", X_OK) && !access("/dev/snd/pcmC0D0c", F_OK) ? "offline, on the iPad (PocketSphinx)" : "off: type instead",
                 aura_llm() ? aura_llm()->name : "none (/etc/slate/aura.conf)");
        lv_obj_t *al = label(k, F_SMALL, C_MUTED, b);
        lv_obj_set_width(al, LV_PCT(100));
        lv_label_set_long_mode(al, LV_LABEL_LONG_WRAP);
        break;
    default:
        k = card(pane, NULL);
        wordmark(k);
        snprintf(b, sizeof(b), "Slate OS %s\nLVGL %d.%d.%d, drawn in software;  icons: Lucide (ISC)",
                 CASCADIA_VERSION, LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR, LVGL_VERSION_PATCH);
        label(k, F_BODY, C_TEXT, b);
        break;
    }
}

static void show_section(sec_t s)
{
    cur = s;
    for (int i = 0; i < S_COUNT; i++) lv_obj_set_style_bg_opa(nav[i], i == (int)s ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_clean(pane);
    lv_obj_scroll_to_y(pane, 0, LV_ANIM_OFF);
    build_section(s);
}

static void on_nav(lv_event_t *e) { show_section((sec_t)(intptr_t)lv_event_get_user_data(e)); }

static void build(void)
{
    scr = theme_screen();
    int w = lv_display_get_horizontal_resolution(NULL), h = lv_display_get_vertical_resolution(NULL);
    lv_obj_t *c = subscreen(scr, "Settings", back);
    lv_obj_add_event_cb(scr, on_unloaded, LV_EVENT_SCREEN_UNLOADED, NULL);
    lv_obj_add_flag(c, LV_OBJ_FLAG_HIDDEN);   /* the header only: the panes below are Settings' own */
    lv_obj_t *side = box(scr);
    lv_obj_set_pos(side, MARGIN, 88);
    lv_obj_set_size(side, 236, h - 88 - 20);
    lv_obj_set_style_radius(side, R_TILE + 2, 0);
    lv_obj_set_style_bg_opa(side, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(side, lv_color_hex(C_SURFACE), 0);
    lv_obj_set_style_border_width(side, 1, 0);
    lv_obj_set_style_border_color(side, lv_color_hex(C_BORDER), 0);
    lv_obj_set_style_pad_all(side, 10, 0);
    lv_obj_set_style_pad_row(side, 4, 0);
    lv_obj_set_flex_flow(side, LV_FLEX_FLOW_COLUMN);
    for (int i = 0; i < S_COUNT; i++) {
        lv_obj_t *n = box(side);
        lv_obj_add_flag(n, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(n, LV_PCT(100), 56);
        lv_obj_set_style_radius(n, R_SMALL, 0);
        lv_obj_set_style_bg_color(n, lv_color_hex(0x3a2a80), 0);
        lv_obj_set_style_pad_hor(n, 12, 0);
        lv_obj_add_event_cb(n, on_nav, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_align(icon_img(n, icons_[i], 20, C_TEXT), LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_align(label(n, F_BODY, C_TEXT, names[i]), LV_ALIGN_LEFT_MID, 32, 0);
        nav[i] = n;
    }
    pane = lv_obj_create(scr);
    lv_obj_remove_style_all(pane);
    lv_obj_set_pos(pane, MARGIN + 236 + 16, 88);
    lv_obj_set_size(pane, w - 2 * MARGIN - 252, h - 88);
    lv_obj_set_style_pad_bottom(pane, 24, 0);
    lv_obj_set_style_pad_row(pane, 12, 0);
    lv_obj_set_flex_flow(pane, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(pane, LV_DIR_VER);
}

void ui_show_settings(void)
{
    if (!scr) build();
    show_section(cur);
    lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_MOVE_LEFT, app_anim_ms(200), 0, false);
}

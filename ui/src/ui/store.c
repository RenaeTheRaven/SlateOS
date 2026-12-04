/*
 * Slate Store: Discover, Apps (by category), Games, Installed, Updates,
 * Settings, and an app's details -- after the approved design.  An item is
 * a game if the index says type=game (or, for older indexes,
 * category=Games); installed, its manifest's type=game puts it in the Games
 * library.
 *
 * The catalog is an index of [id] sections (target/store-preview.index has
 * the format): the repository's index.txt when /etc/slate/store.conf names
 * one (repo=URL, fetched with wget), else the preview catalog shipped in the
 * image, whose apps are shown but cannot be installed.  Each app says what it
 * runs on (arch=, boards=, min_ram_mb=); the Store checks that against this
 * device and says so.  Installing runs slate-pkg (download over Wi-Fi, check
 * the index's SHA-256, unpack into RAM, register the manifest); then the app
 * table is reloaded and the app is in All apps.
 */
#include "app.h"
#include "sys/proc.h"
#include "ui/apps.h"
#include "ui/stats.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>

#define MAX_ITEMS 64
#define PREVIEW "/usr/share/slate/store/preview.index"
#define CONF "/etc/slate/store.conf"
#define CACHE "/tmp/slate-store/index.txt"
#define PKG "/usr/local/bin/slate-pkg"

typedef struct {
    char id[32], name[48], category[24], summary[64], description[256], version[16], icon[24];
    char arch[16], boards[64], url[256], sha256[72];
    uint32_t color;
    long size;
    int min_ram_mb;
    bool featured, preview, game;
} item_t;

static item_t items[MAX_ITEMS];
static int nitems;
static char repo[256], source[96];
static bool fetching, busy_install;

typedef enum { P_DISCOVER, P_APPS, P_GAMES, P_INSTALLED, P_UPDATES, P_SETTINGS, P_COUNT } pane_t;
static const char *const pane_names[P_COUNT] = {"Discover", "Apps", "Games", "Installed", "Updates", "Settings"};
static const char *const pane_icons[P_COUNT] = {"house", "layout-grid", "gamepad-2", "hard-drive", "refresh-cw", "settings"};
static const struct { const char *name, *icon; uint32_t color; } cats[] = {
    {"Entertainment", "circle-play", 0x1f8a6a}, {"Games", "gamepad-2", 0x5a4fb0}, {"Productivity", "briefcase", 0x7f8a2a},
    {"Utilities", "wrench", 0x4a5f80},          {"Creative", "brush", 0x9a3f7f}, {"System", "layers", 0x55576a},
};

static lv_obj_t *scr, *pane, *nav[P_COUNT], *nav_badge[3], *search;
static pane_t cur = P_DISCOVER;
static char filter_cat[24];

/* ------------------------------------------------------------- catalog --- */

static void parse(const char *text)
{
    nitems = 0;
    item_t *it = NULL;
    const char *p = text;
    while (*p) {
        int len = (int)strcspn(p, "\n");
        char line[320];
        snprintf(line, sizeof(line), "%.*s", len < 319 ? len : 319, p);
        p += len + (p[len] == '\n');
        if (line[0] == '#' || !line[0]) continue;
        if (line[0] == '[') {
            if (nitems >= MAX_ITEMS) break;
            it = &items[nitems++];
            memset(it, 0, sizeof(*it));
            sscanf(line, "[%31[a-z0-9-]]", it->id);
            snprintf(it->icon, sizeof(it->icon), "shopping-bag");
            it->color = 0x5a3fd6;
            continue;
        }
        if (!it) continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char *k = line, *v = eq + 1;
#define S(f) else if (!strcmp(k, #f)) snprintf(it->f, sizeof(it->f), "%s", v)
        if (0) {}
        S(name); S(category); S(summary); S(description); S(version); S(icon); S(arch); S(boards); S(url); S(sha256);
        else if (!strcmp(k, "color") && v[0] == '#') it->color = (uint32_t)strtoul(v + 1, NULL, 16);
        else if (!strcmp(k, "size")) it->size = atol(v);
        else if (!strcmp(k, "min_ram_mb")) it->min_ram_mb = atoi(v);
        else if (!strcmp(k, "featured")) it->featured = !strcmp(v, "yes");
        else if (!strcmp(k, "preview")) it->preview = !strcmp(v, "yes");
        else if (!strcmp(k, "type")) it->game = !strcmp(v, "game");
#undef S
    }
    for (int i = 0; i < nitems; i++) {
        if (!strcmp(items[i].category, "Games")) items[i].game = true;
        if (items[i].game && !items[i].category[0]) snprintf(items[i].category, sizeof(items[i].category), "Games");
    }
    for (int i = 0; i < nitems; i++)
        if (!icon_dsc(items[i].icon, 20)) snprintf(items[i].icon, sizeof(items[i].icon), "shopping-bag");
}

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    static char buf[65536];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = 0;
    return buf;
}

static void load_preview(void)
{
    char *t = slurp(PREVIEW);
    if (t) { parse(t); snprintf(source, sizeof(source), "Preview catalog: no repository yet"); }
    else { nitems = 0; snprintf(source, sizeof(source), "No catalog (no %s)", PREVIEW); }
}

static item_t *find_item(const char *id)
{
    for (int i = 0; i < nitems; i++) if (!strcmp(items[i].id, id)) return &items[i];
    return NULL;
}

/* ------------------------------------------------------- compatibility --- */

static const char *this_board(void)
{
    static char b[16];
    if (b[0]) return b;
    char c[256] = "";
    FILE *f = fopen("/proc/device-tree/compatible", "r");
    if (f) {
        size_t n = fread(c, 1, sizeof(c) - 1, f);
        fclose(f);
        for (size_t i = 0; i < n; i++) if (!c[i]) c[i] = ' ';
        c[n] = 0;
    }
    snprintf(b, sizeof(b), strstr(c, "k93ap") ? "k93" : strstr(c, "p105ap") ? "p105" : "other");
    return b;
}

/* NULL if it runs here, else why not */
static const char *incompatible(const item_t *it)
{
    static char why[96];
    struct utsname u;
    uname(&u);
    bool armv7 = !strncmp(u.machine, "armv7", 5);
    if (it->arch[0] && strcmp(it->arch, "any") && !(armv7 && !strcmp(it->arch, "armv7"))) {
        snprintf(why, sizeof(why), "Built for %s, this iPad is %s", it->arch, u.machine);
        return why;
    }
    if (it->boards[0] && strcmp(it->boards, "any")) {
        char list[80];
        snprintf(list, sizeof(list), ",%s,", it->boards);
        char me[24];
        snprintf(me, sizeof(me), ",%s,", this_board());
        if (!strstr(list, me)) { snprintf(why, sizeof(why), "Not made for this iPad (%s)", this_board()); return why; }
    }
    if (it->min_ram_mb && stats.mem.total_kb / 1024 < it->min_ram_mb) {
        snprintf(why, sizeof(why), "Needs %d MB of memory, this iPad has %ld", it->min_ram_mb, stats.mem.total_kb / 1024);
        return why;
    }
    return NULL;
}

static void fmt_size(long b, char *out, int len)
{
    if (b >= 1000000) snprintf(out, len, "%.1f MB", b / 1e6);
    else if (b > 0) snprintf(out, len, "%ld KB", (b + 999) / 1000);
    else snprintf(out, len, "-");
}

static capp_t *installed_app(const char *id)
{
    capp_t *a = apps_find(id);
    return a && a->installed ? a : NULL;
}

static int count_installed(void)
{
    int n = 0;
    for (int i = 0; i < apps_count(); i++) n += apps_get(i)->installed;
    return n;
}

static int count_updates(void)
{
    int n = 0;
    for (int i = 0; i < nitems; i++) {
        capp_t *a = installed_app(items[i].id);
        if (a && a->version[0] && strcmp(a->version, items[i].version)) n++;
    }
    return n;
}

/* ---------------------------------------------------------------- panes --- */

static void show_pane(pane_t p);

static void on_item(lv_event_t *e) { ui_show_store_app(((item_t *)lv_event_get_user_data(e))->id); }

static lv_obj_t *app_card(lv_obj_t *parent, item_t *it, int w)
{
    lv_obj_t *c = box(parent);
    lv_obj_set_size(c, w, 132);
    make_pressable(c);
    lv_obj_set_style_radius(c, R_TILE, 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(c, lv_color_hex(C_SURFACE_2), 0);
    lv_obj_set_style_border_width(c, 1, 0);
    lv_obj_set_style_border_color(c, lv_color_hex(C_BORDER), 0);
    lv_obj_add_event_cb(c, on_item, LV_EVENT_CLICKED, it);
    lv_obj_t *ic = icon(c, it->icon, it->color, 52);
    lv_obj_align(ic, LV_ALIGN_TOP_MID, 0, 14);
    lv_obj_t *n = label(c, F_BODY, C_TEXT, it->name);
    lv_obj_align(n, LV_ALIGN_TOP_MID, 0, 74);
    lv_obj_t *s = label(c, F_SMALL, C_MUTED, it->category);
    lv_obj_align(s, LV_ALIGN_TOP_MID, 0, 98);
    return c;
}

static lv_obj_t *app_row(lv_obj_t *parent, item_t *it, capp_t *a)
{
    lv_obj_t *r = box(parent);
    lv_obj_set_size(r, LV_PCT(100), 76);
    make_pressable(r);
    lv_obj_set_style_radius(r, R_SMALL, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(r, lv_color_hex(C_SURFACE_2), 0);
    lv_obj_set_style_border_width(r, 1, 0);
    lv_obj_set_style_border_color(r, lv_color_hex(C_BORDER), 0);
    lv_obj_set_style_pad_hor(r, 12, 0);
    if (it) lv_obj_add_event_cb(r, on_item, LV_EVENT_CLICKED, it);
    lv_obj_t *ic = icon(r, it ? it->icon : a->icon, it ? it->color : a->color, 52);
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *n = label(r, F_LABEL, C_TEXT, it ? it->name : a->name);
    lv_obj_align(n, LV_ALIGN_TOP_LEFT, 66, 12);
    char b[128], sz[16];
    if (it) {
        fmt_size(it->size, sz, sizeof(sz));
        snprintf(b, sizeof(b), "%s  -  v%s  -  %s%s", it->category, it->version, sz, it->preview ? "  -  Preview" : "");
    } else {
        snprintf(b, sizeof(b), "Installed%s%s", a->version[0] ? "  -  v" : "", a->version);
    }
    lv_obj_t *s = label(r, F_SMALL, C_MUTED, b);
    lv_obj_align(s, LV_ALIGN_TOP_LEFT, 66, 42);
    lv_obj_align(icon_img(r, "chevron-right", 20, C_DIM), LV_ALIGN_RIGHT_MID, 0, 0);
    return r;
}

static lv_obj_t *heading(lv_obj_t *parent, const char *t)
{
    lv_obj_t *h = label(parent, F_LABEL, C_TEXT, t);
    lv_obj_set_style_pad_top(h, 6, 0);
    return h;
}

static void build_discover(void)
{
    item_t *f = NULL;
    for (int i = 0; i < nitems && !f; i++) if (items[i].featured) f = &items[i];
    if (!f && nitems) f = &items[0];
    if (f) {
        lv_obj_t *b = box(pane);
        lv_obj_set_size(b, LV_PCT(100), 150);
        make_pressable(b);
        lv_obj_set_style_radius(b, R_TILE, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x2a1a6a), 0);
        lv_obj_set_style_bg_grad_color(b, lv_color_hex(0x6a3fd6), 0);
        lv_obj_set_style_bg_grad_dir(b, LV_GRAD_DIR_HOR, 0);
        lv_obj_set_style_border_width(b, 1, 0);
        lv_obj_set_style_border_color(b, lv_color_hex(C_BORDER_HI), 0);
        lv_obj_set_style_pad_all(b, 20, 0);
        lv_obj_add_event_cb(b, on_item, LV_EVENT_CLICKED, f);
        lv_obj_align(label(b, F_BODY, 0xd9ccff, "Featured app"), LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_align(label(b, F_HEAD, C_TEXT, f->name), LV_ALIGN_TOP_LEFT, 0, 26);
        lv_obj_align(label(b, F_BODY, 0xe6defe, f->summary), LV_ALIGN_TOP_LEFT, 0, 66);
        lv_obj_t *ic = icon_img(b, f->icon, 44, 0xffffff);
        lv_obj_align(ic, LV_ALIGN_RIGHT_MID, -10, -14);
        lv_obj_t *bt = pill_icon_button(b, "download", f->preview ? "Preview" : "Install", C_ACCENT, on_item, f);
        lv_obj_align(bt, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    }
    heading(pane, "Trending");
    lv_obj_t *row = box(pane);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(row, 12, 0);
    lv_obj_set_style_pad_row(row, 12, 0);
    int shown = 0;
    for (int i = 0; i < nitems && shown < 8; i++) {
        if (&items[i] == f) continue;
        if (search && lv_textarea_get_text(search)[0] && !strcasestr(items[i].name, lv_textarea_get_text(search))) continue;
        app_card(row, &items[i], 150);
        shown++;
    }
    if (!shown) label(row, F_BODY, C_MUTED, nitems ? "No match." : "The catalog is empty.");
    label(pane, F_SMALL, C_DIM, source);
}

static void on_cat(lv_event_t *e)
{
    const char *c = lv_event_get_user_data(e);
    snprintf(filter_cat, sizeof(filter_cat), "%s", strcmp(c, filter_cat) ? c : "");
    show_pane(P_APPS);
}

static bool matches(const item_t *it)
{
    const char *q = search ? lv_textarea_get_text(search) : "";
    return !q[0] || strcasestr(it->name, q);
}

/* the apps, a row of category chips above them (tap one again: all) */
static void build_apps(void)
{
    lv_obj_t *g = box(pane);
    lv_obj_set_size(g, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(g, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(g, 10, 0);
    lv_obj_set_style_pad_row(g, 10, 0);
    for (unsigned i = 0; i < sizeof(cats) / sizeof(cats[0]); i++) {
        if (!strcmp(cats[i].name, "Games")) continue;
        bool on = !strcmp(filter_cat, cats[i].name);
        lv_obj_t *c = pill_icon_button(g, cats[i].icon, cats[i].name, on ? cats[i].color : C_SURFACE_HI, on_cat,
                                       (void *)cats[i].name);
        lv_obj_set_style_pad_ver(c, 8, 0);
        if (on) {
            lv_obj_set_style_border_width(c, 1, 0);
            lv_obj_set_style_border_color(c, lv_color_hex(C_BORDER_HI), 0);
        }
    }
    heading(pane, filter_cat[0] ? filter_cat : "All apps");
    int n = 0;
    for (int i = 0; i < nitems; i++) {
        item_t *it = &items[i];
        if (it->game || !matches(it) || (filter_cat[0] && strcmp(it->category, filter_cat))) continue;
        app_row(pane, it, NULL);
        n++;
    }
    if (!n) label(pane, F_BODY, C_MUTED, "Nothing here yet.");
}

static void build_games(void)
{
    int n = 0;
    lv_obj_t *row = NULL;
    for (int i = 0; i < nitems; i++) {
        item_t *it = &items[i];
        if (!it->game || !matches(it)) continue;
        if (!row) {
            heading(pane, "Games");
            row = box(pane);
            lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
            lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW_WRAP);
            lv_obj_set_style_pad_column(row, 12, 0);
            lv_obj_set_style_pad_row(row, 12, 0);
        }
        lv_obj_t *c = app_card(row, it, 168);
        if (installed_app(it->id)) {
            lv_obj_t *t = label(c, F_SMALL, C_GREEN, "Installed");
            lv_obj_align(t, LV_ALIGN_TOP_RIGHT, -8, 6);
        }
        n++;
    }
    if (!n) label(pane, F_BODY, C_MUTED, nitems ? "No games in this catalog yet." : "The catalog is empty.");
    label(pane, F_SMALL, C_DIM, "Installed games are in the Games library: the Games tile on Start, or the Games tab of All apps.");
}

static void build_installed(void)
{
    heading(pane, "From Slate Store");
    int n = 0;
    for (int i = 0; i < apps_count(); i++) {
        capp_t *a = apps_get(i);
        if (!a->installed) continue;
        app_row(pane, find_item(a->id), a);
        n++;
    }
    if (!n) label(pane, F_BODY, C_MUTED, "Nothing installed from the Store yet.");
    heading(pane, "Built in");
    char b[512] = "";
    for (int i = 0; i < apps_count(); i++) {
        capp_t *a = apps_get(i);
        if (a->installed || !a->open) continue;
        if (b[0]) strncat(b, ",  ", sizeof(b) - strlen(b) - 1);
        strncat(b, a->name, sizeof(b) - strlen(b) - 1);
    }
    lv_obj_t *l = label(pane, F_BODY, C_MUTED, b);
    lv_obj_set_width(l, LV_PCT(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
}

static void build_updates(void)
{
    int n = 0;
    for (int i = 0; i < nitems; i++) {
        capp_t *a = installed_app(items[i].id);
        if (a && a->version[0] && strcmp(a->version, items[i].version)) { app_row(pane, &items[i], NULL); n++; }
    }
    if (!n) label(pane, F_BODY, C_MUTED, "Everything is up to date.");
}

static void fetch(void);
static void on_refresh(lv_event_t *e) { fetch(); }

static void build_settings(void)
{
    lv_obj_t *k = card(pane, "REPOSITORY");
    label(k, F_BODY, C_TEXT, repo[0] ? repo : "None configured");
    lv_obj_t *x = label(k, F_SMALL, C_MUTED,
                        "Set one with a line repo=https://... in /etc/slate/store.conf. Until then the Store shows the\n"
                        "preview catalog: the apps of the design, which cannot be installed yet.");
    lv_obj_set_width(x, LV_PCT(100));
    label(k, F_SMALL, C_DIM, source);
    pill_icon_button(k, "refresh-cw", fetching ? "Refreshing..." : "Refresh", C_SURFACE_HI, on_refresh, NULL);
    k = card(pane, "THIS DEVICE");
    struct utsname u;
    uname(&u);
    char b[160];
    snprintf(b, sizeof(b), "Board %s, %s, %ld MB of memory. Installs go to RAM: a reboot forgets them.", this_board(),
             u.machine, stats.mem.total_kb / 1024);
    label(k, F_BODY, C_TEXT, b);
}

static void update_badges(void)
{
    int n[3] = {count_installed(), count_updates(), 0};
    for (int i = 0; i < 2; i++) {
        if (!nav_badge[i]) continue;
        char b[8];
        snprintf(b, sizeof(b), "%d", n[i]);
        lv_label_set_text(nav_badge[i], b);
        if (n[i]) lv_obj_remove_flag(nav_badge[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(nav_badge[i], LV_OBJ_FLAG_HIDDEN);
    }
}

static void show_pane(pane_t p)
{
    cur = p;
    if (p != P_APPS) filter_cat[0] = 0;
    for (int i = 0; i < P_COUNT; i++) {
        lv_obj_set_style_bg_opa(nav[i], i == (int)p ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    }
    lv_obj_clean(pane);
    lv_obj_scroll_to_y(pane, 0, LV_ANIM_OFF);
    switch (p) {
    case P_DISCOVER: build_discover(); break;
    case P_APPS: build_apps(); break;
    case P_GAMES: build_games(); break;
    case P_INSTALLED: build_installed(); break;
    case P_UPDATES: build_updates(); break;
    default: build_settings(); break;
    }
    update_badges();
}

static void on_nav(lv_event_t *e) { show_pane((pane_t)(intptr_t)lv_event_get_user_data(e)); }

static void fetched(int status, const char *out, void *user)
{
    fetching = false;
    char *t = slurp(CACHE);
    if (status == 0 && t && strchr(t, '[')) {
        parse(t);
        const char *by = strstr(out, "signed by ");
        if (by) snprintf(source, sizeof(source), "Repository: %d apps, signed (%.*s)", nitems, (int)strcspn(by + 10, "\n"), by + 10);
        else snprintf(source, sizeof(source), "Repository: %d apps, UNSIGNED (allowed in store.conf)", nitems);
    } else {
        load_preview();
        const char *err = strstr(out, "error: ");
        snprintf(source, sizeof(source), "%.*s -- the preview catalog", err ? (int)strcspn(err + 7, "\n") : 22,
                 err ? err + 7 : "Repository not reachable");
        if (err) ui_notify("shopping-bag", "Slate Store", err + 7);
    }
    if (scr && lv_screen_active() == scr) show_pane(cur);
}

static void fetch(void)
{
    repo[0] = 0;
    char *c = slurp(CONF);
    if (c) {
        const char *r = strstr(c, "repo=");
        if (r) snprintf(repo, sizeof(repo), "%.*s", (int)strcspn(r + 5, "\n \t"), r + 5);
    }
    if (!repo[0]) { load_preview(); if (scr) show_pane(cur); return; }
    if (fetching) return;
    char cmd[400];
    /* slate-pkg checks the index's signature before it is kept */
    snprintf(cmd, sizeof(cmd), PKG " fetch-index '%s' " CACHE " 2>&1", repo);
    if (proc_run(cmd, fetched, NULL) == 0) {
        fetching = true;
        snprintf(source, sizeof(source), "Fetching %s ...", repo);
    }
}

static void back(lv_event_t *e) { ui_show_start(); }

static void on_search(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    lv_obj_t *kb = lv_obj_get_user_data(search);
    if (c == LV_EVENT_FOCUSED) {
        if (!kb) {
            kb = lv_keyboard_create(lv_layer_top());
            lv_obj_set_size(kb, LV_PCT(100), 300);
            lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
            lv_keyboard_set_textarea(kb, search);
            lv_obj_set_user_data(search, kb);
            lv_obj_add_event_cb(kb, on_search, LV_EVENT_READY, NULL);
            lv_obj_add_event_cb(kb, on_search, LV_EVENT_CANCEL, NULL);
        }
    } else if (c == LV_EVENT_READY || c == LV_EVENT_CANCEL) {
        if (kb) { lv_obj_delete(kb); lv_obj_set_user_data(search, NULL); }
        lv_obj_remove_state(search, LV_STATE_FOCUSED);
        show_pane(cur == P_APPS || cur == P_GAMES ? cur : P_DISCOVER);
    }
}

static void build(void)
{
    scr = theme_screen();
    int h = lv_display_get_vertical_resolution(NULL), w = lv_display_get_horizontal_resolution(NULL);
    lv_obj_t *back_btn = lv_button_create(scr);
    lv_obj_set_pos(back_btn, MARGIN - 6, 20);
    lv_obj_set_size(back_btn, 48, 48);
    lv_obj_set_style_bg_color(back_btn, lv_color_hex(C_SURFACE), 0);
    lv_obj_set_style_border_width(back_btn, 1, 0);
    lv_obj_set_style_border_color(back_btn, lv_color_hex(C_BORDER), 0);
    lv_obj_set_style_shadow_width(back_btn, 0, 0);
    lv_obj_set_style_radius(back_btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_center(icon_img(back_btn, "chevron-left", 28, C_TEXT));
    lv_obj_add_event_cb(back_btn, back, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lg = logo(scr, 28);
    lv_obj_align_to(lg, back_btn, LV_ALIGN_OUT_RIGHT_MID, 16, 0);
    lv_obj_t *t = label(scr, F_TITLE, C_TEXT, "Slate Store");
    lv_obj_align_to(t, lg, LV_ALIGN_OUT_RIGHT_MID, 10, 0);

    search = lv_textarea_create(scr);
    lv_textarea_set_one_line(search, true);
    lv_textarea_set_placeholder_text(search, "Search apps...");
    lv_obj_set_size(search, 360, 46);
    lv_obj_align(search, LV_ALIGN_TOP_RIGHT, -MARGIN, 21);
    lv_obj_set_style_radius(search, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(search, lv_color_hex(C_SURFACE), 0);
    lv_obj_set_style_border_color(search, lv_color_hex(C_BORDER), 0);
    lv_obj_set_style_pad_left(search, 20, 0);
    lv_obj_add_event_cb(search, on_search, LV_EVENT_FOCUSED, NULL);

    /* the sidebar */
    lv_obj_t *side = box(scr);
    lv_obj_set_pos(side, MARGIN, 92);
    lv_obj_set_size(side, 210, h - 92 - 24);
    lv_obj_set_style_radius(side, R_TILE + 2, 0);
    lv_obj_set_style_bg_opa(side, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(side, lv_color_hex(C_SURFACE), 0);
    lv_obj_set_style_border_width(side, 1, 0);
    lv_obj_set_style_border_color(side, lv_color_hex(C_BORDER), 0);
    lv_obj_set_style_pad_all(side, 10, 0);
    lv_obj_set_style_pad_row(side, 6, 0);
    lv_obj_set_flex_flow(side, LV_FLEX_FLOW_COLUMN);
    for (int i = 0; i < P_COUNT; i++) {
        lv_obj_t *n = box(side);
        lv_obj_add_flag(n, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(n, LV_PCT(100), 50);
        lv_obj_set_style_radius(n, R_SMALL, 0);
        lv_obj_set_style_bg_color(n, lv_color_hex(0x3a2a80), 0);
        lv_obj_set_style_pad_hor(n, 12, 0);
        lv_obj_add_event_cb(n, on_nav, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_align(icon_img(n, pane_icons[i], 20, C_TEXT), LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_align(label(n, F_BODY, C_TEXT, pane_names[i]), LV_ALIGN_LEFT_MID, 32, 0);
        if (i == P_INSTALLED || i == P_UPDATES) {
            lv_obj_t *bd = label(n, F_SMALL, C_TEXT, "0");
            lv_obj_set_style_bg_opa(bd, LV_OPA_COVER, 0);
            lv_obj_set_style_bg_color(bd, lv_color_hex(C_ACCENT), 0);
            lv_obj_set_style_radius(bd, 6, 0);
            lv_obj_set_style_pad_hor(bd, 7, 0);
            lv_obj_set_style_pad_ver(bd, 2, 0);
            lv_obj_align(bd, LV_ALIGN_RIGHT_MID, 0, 0);
            nav_badge[i == P_INSTALLED ? 0 : 1] = bd;
        }
        nav[i] = n;
    }

    pane = lv_obj_create(scr);
    lv_obj_remove_style_all(pane);
    lv_obj_set_pos(pane, MARGIN + 210 + 16, 92);
    lv_obj_set_size(pane, w - MARGIN * 2 - 226, h - 92);
    lv_obj_set_style_pad_bottom(pane, 24, 0);
    lv_obj_set_style_pad_row(pane, 12, 0);
    lv_obj_set_flex_flow(pane, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(pane, LV_DIR_VER);
}

void ui_show_store_games(void)
{
    cur = P_GAMES;
    ui_show_store();
}

void ui_show_store(void)
{
    bool first = !scr;
    if (!scr) build();
    if (first) fetch();
    show_pane(cur);
    lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_MOVE_LEFT, app_anim_ms(200), 0, false);
}

/* --------------------------------------------------------- app details --- */

static lv_obj_t *dscr, *dcontent, *dmsg;
static char did[32];

static void dback(lv_event_t *e)
{
    if (!scr) build();
    show_pane(cur);
    lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_MOVE_RIGHT, app_anim_ms(200), 0, false);
}

static void installed_done(int status, const char *out, void *user)
{
    busy_install = false;
    char b[160];
    const char *last = out;
    for (const char *p = out; *p; p++) if (p[0] == '\n' && p[1]) last = p + 1;
    snprintf(b, sizeof(b), "%.*s", (int)strcspn(last, "\n"), last);
    item_t *it = find_item(did);
    if (status == 0) {
        apps_reload();
        ui_notify("download", it ? it->name : did, b);
    } else {
        ui_notify("info", "Slate Store", b);
    }
    ui_show_store_app(did);
}

/* a URL that can go between single quotes in slate-pkg's command */
static bool safe_url(const item_t *it)
{
    return !strpbrk(it->url, "'\\\n") && strspn(it->sha256, "0123456789abcdef") == 64 && strlen(it->sha256) == 64;
}

/* installing, updating and removing: the administrator's, if the policy
 * says so (Settings > Security) */
static void gated(const char *why, admin_cb_t fn)
{
    if (policy_admin_installs()) admin_require(why, fn, NULL);
    else fn(NULL);
}

static void do_install(void *u)
{
    item_t *it = find_item(did);
    if (!it || it->preview || busy_install || !safe_url(it)) return;
    char cmd[512];
    if (installed_app(it->id)) snprintf(cmd, sizeof(cmd), PKG " remove %s 2>&1", it->id);
    else snprintf(cmd, sizeof(cmd), PKG " install %s '%s%s%s' %s 2>&1", it->id,
                  strstr(it->url, "://") ? "" : repo, strstr(it->url, "://") ? "" : "/", it->url, it->sha256);
    if (proc_run(cmd, installed_done, NULL) == 0) {
        busy_install = true;
        lv_label_set_text(dmsg, installed_app(it->id) ? "Removing..." : "Downloading and installing...");
    }
}

static void on_install(lv_event_t *e)
{
    gated(installed_app(did) ? "Removing an app" : "Installing an app", do_install);
}

static void on_open(lv_event_t *e) { apps_launch(apps_find(did)); }

/* an update is the new version installed over the old (slate-pkg replaces
 * the app's directory and manifest) */
static void do_update(void *u)
{
    item_t *it = find_item(did);
    if (!it || it->preview || busy_install || !safe_url(it)) return;
    char cmd[512];
    snprintf(cmd, sizeof(cmd), PKG " install %s '%s%s%s' %s 2>&1", it->id, strstr(it->url, "://") ? "" : repo,
             strstr(it->url, "://") ? "" : "/", it->url, it->sha256);
    if (proc_run(cmd, installed_done, NULL) == 0) {
        busy_install = true;
        lv_label_set_text(dmsg, "Downloading and installing the update...");
    }
}

static void on_update(lv_event_t *e) { gated("Updating an app", do_update); }

void ui_show_store_app(const char *id_in)
{
    /* id_in may be did itself (after an install): copied first, as an
     * overlapping snprintf would empty it */
    char id[32];
    snprintf(id, sizeof(id), "%s", id_in);
    item_t *it = find_item(id);
    if (!it) return;
    snprintf(did, sizeof(did), "%s", id);
    if (!dscr) {
        dscr = theme_screen();
        dcontent = subscreen_crumb(dscr, "Slate Store", "App details", dback);
    }
    lv_obj_clean(dcontent);
    lv_obj_t *k = card(dcontent, NULL);
    lv_obj_t *top = box(k);
    lv_obj_set_size(top, LV_PCT(100), 96);
    lv_obj_t *ic = icon(top, it->icon, it->color, 88);
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_align(label(top, F_HEAD, C_TEXT, it->name), LV_ALIGN_TOP_LEFT, 108, 4);
    char b[128], sz[16];
    fmt_size(it->size, sz, sizeof(sz));
    snprintf(b, sizeof(b), "%s\nv%s  -  %s", it->category, it->version, sz);
    lv_obj_align(label(top, F_BODY, C_MUTED, b), LV_ALIGN_TOP_LEFT, 108, 44);
    capp_t *a = installed_app(it->id);
    const char *why = incompatible(it);
    lv_obj_t *btn;
    if (it->preview)
        btn = pill_icon_button(top, "info", "Preview", C_SURFACE_HI, NULL, NULL);
    else if (a)
        btn = pill_icon_button(top, "trash-2", "Remove", C_SURFACE_HI, on_install, NULL);
    else
        btn = pill_icon_button(top, "download", "Install", why ? C_SURFACE_HI : C_ACCENT, why ? NULL : on_install, NULL);
    lv_obj_align(btn, LV_ALIGN_TOP_RIGHT, 0, 6);
    if (a) {
        bool newer = a->version[0] && strcmp(a->version, it->version);
        lv_obj_t *o = newer ? pill_icon_button(top, "download", "Update", C_ACCENT, on_update, NULL)
                            : pill_icon_button(top, "play", "Open", C_ACCENT, on_open, NULL);
        lv_obj_align(o, LV_ALIGN_TOP_RIGHT, -150, 6);
        if (newer) {
            char v[64];
            snprintf(v, sizeof(v), "Installed v%s, v%s available", a->version, it->version);
            lv_obj_align(label(top, F_SMALL, C_ACCENT_2, v), LV_ALIGN_BOTTOM_RIGHT, 0, 0);
        }
    }
    lv_obj_t *cp = box(k);
    lv_obj_set_size(cp, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(cp, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(cp, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(cp, 8, 0);
    icon_img(cp, why ? "x" : "circle-check", 20, why ? C_RED : C_GREEN);
    label(cp, F_BODY, why ? C_RED : C_GREEN, why ? why : "Runs on this iPad");
    lv_obj_t *d = label(k, F_BODY, C_TEXT, it->description[0] ? it->description : it->summary);
    lv_obj_set_width(d, LV_PCT(100));
    lv_label_set_long_mode(d, LV_LABEL_LONG_WRAP);
    dmsg = label(k, F_SMALL, C_MUTED, it->preview ? "A preview of the catalog: this app is not in a repository yet." : "");
    lv_obj_set_width(dmsg, LV_PCT(100));
    if (lv_screen_active() != dscr) lv_screen_load_anim(dscr, LV_SCR_LOAD_ANIM_MOVE_LEFT, app_anim_ms(200), 0, false);
}

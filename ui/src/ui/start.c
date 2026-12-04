/*
 * Start: Slate OS's home screen, after the approved design (NewOSIpad.png),
 * on the iPad's own 1024x768.
 *
 * The wallpaper is behind everything (cached, drawn as it is: misc.c), the
 * header holds the mark, the version, the status and the greeting with the
 * date, and AURA, the notifications bell and All apps; the tiles sit on a
 * grid of 24 fine columns (27.8 px, 12 px apart) and rows of 34 px:
 *
 *   small 3x2 (107x80)  medium 6x4 (227x172)  wide 8x4 (307x172)  large 10x4 (387x172)
 *
 * packed in order, each into the first place it fits, so that the default
 * layout is the design's: Clock, Weather, Calendar; AURA, Music and four
 * small tiles two by two; a row of small tiles and the All apps tile at the
 * right.  The grid scrolls when there are more.  The tiles are a little
 * transparent over the wallpaper (one blend, no blur), with a thin light
 * edge.  Live tiles change a label only when its text changes.
 *
 * Long-press a tile to customise (move, resize, unpin); Done or a tap on the
 * empty grid ends it.  Kept in /etc/cascadia-ui/start.conf.
 */
#include "app.h"
#include "ui/apps.h"
#include "ui/aura.h"
#include "ui/live.h"
#include "ui/stats.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define COLS 24
#define MX 40               /* the side margins */
#define CG 12               /* gap between columns and rows */
#define RH 34               /* a row */
#define GRID_Y 140
#define MAX_PINS 48
#define START_CONF "/etc/cascadia-ui/start.conf"
static int TILE_OPA = 222;   /* the wallpaper shows through, a little (Settings > Wallpaper) */
static lv_obj_t *wall;       /* the wallpaper, behind everything */

typedef struct {
    capp_t *app;
    char id[32];
    tsize_t size;
    lv_obj_t *obj;
    int col, row;
    lv_obj_t *l[4];
    lv_obj_t *deg, *wx_icon, *hand[2];
    lv_point_precise_t hp[2][2];
    unsigned seq;
    int minute;
} pin_t;

static pin_t pins[MAX_PINS];
static int npins;
static int W, H;
static double CU;           /* a column's width */
static lv_obj_t *scr, *grid, *all_tile, *st_time, *st_bat, *st_bat_ic, *st_net, *greet, *date_lbl;
static lv_obj_t *btn_aura, *btn_bell, *bell_dot, *btn_apps, *btn_done, *edit_hint, *btn_unpin, *btn_resize;
static bool editing, dragging, suppress_click, scrolling;
static int sel = -1, drag_moved, demo_dir;

static const int SPAN[TS_COUNT][2] = {{3, 2}, {6, 4}, {8, 4}, {10, 4}};

static int col_x(int c) { return MX + (int)lround(c * (CU + CG)); }
static int span_w(int n) { return (int)lround(n * CU + (n - 1) * CG); }
static int row_y(int r) { return r * (RH + CG); }
static int span_h(int n) { return n * RH + (n - 1) * CG; }
static int tile_w(tsize_t s) { return span_w(SPAN[s][0]); }
static int tile_h(tsize_t s) { return span_h(SPAN[s][1]); }

static void set_text(lv_obj_t *l, const char *s)
{
    if (l && strcmp(lv_label_get_text(l), s)) lv_label_set_text(l, s);
}

/* ------------------------------------------------------------- layout --- */

static void save(void)
{
    mkdir("/etc/cascadia-ui", 0755);
    FILE *f = fopen(START_CONF ".tmp", "w");
    if (!f) return;
    fprintf(f, "# Slate OS Start: one tile a line, in order: app size\n# offered games\n");
    for (int i = 0; i < npins; i++) fprintf(f, "%s %s\n", pins[i].id, tsize_name(pins[i].size));
    if (fclose(f) == 0) rename(START_CONF ".tmp", START_CONF);
}

static void add_pin(capp_t *a, tsize_t s)
{
    if (!a || npins >= MAX_PINS) return;
    if (!(a->sizes & TS_BIT(s))) s = a->def_size;
    memset(&pins[npins], 0, sizeof(pins[0]));
    pins[npins].app = a;
    snprintf(pins[npins].id, sizeof(pins[npins].id), "%s", a->id);
    pins[npins].size = s;
    pins[npins].minute = -1;
    npins++;
}

static void defaults(void)
{
    static const struct { const char *id; tsize_t s; } d[] = {
        {"clock", TS_LARGE},    {"weather", TS_WIDE},     {"calendar", TS_MEDIUM},
        {"aura", TS_LARGE},     {"music", TS_WIDE},       {"settings", TS_SMALL}, {"wifi", TS_SMALL},
        {"files", TS_SMALL},    {"photos", TS_SMALL},     {"notes", TS_SMALL},    {"calculator", TS_SMALL},
        {"terminal", TS_SMALL}, {"store", TS_SMALL},      {"games", TS_SMALL},
    };
    npins = 0;
    for (unsigned i = 0; i < sizeof(d) / sizeof(d[0]); i++) add_pin(apps_find(d[i].id), d[i].s);
}

static void load(void)
{
    npins = 0;
    FILE *f = fopen(START_CONF, "r");
    if (!f) f = fopen("/usr/share/slate/start.conf", "r");
    bool offered = false;   /* the layout has seen the Games tile (pinned, or taken off) */
    if (f) {
        char line[96], id[40], sz[16];
        while (fgets(line, sizeof(line), f)) {
            tsize_t s;
            if (!strncmp(line, "# offered games", 15)) offered = true;
            if (line[0] == '#' || sscanf(line, "%39s %15s", id, sz) != 2 || !tsize_parse(sz, &s)) continue;
            capp_t *a = apps_find(id);
            bool dup = false;
            for (int i = 0; i < npins; i++) if (pins[i].app == a) dup = true;
            if (a && !dup) add_pin(a, s);
        }
        fclose(f);
    }
    if (!npins) defaults();
    else if (!offered && !start_is_pinned("games")) {
        /* a layout from before v0.4's Games tile: add it once, after the Store */
        add_pin(apps_find("games"), TS_SMALL);
        save();
    }
}

static unsigned char used[96][COLS];

static bool fits(int r, int c, int w, int h)
{
    if (c + w > COLS || r + h > 96) return false;
    for (int y = r; y < r + h; y++)
        for (int x = c; x < c + w; x++) if (used[y][x]) return false;
    return true;
}

static void mark(int r, int c, int w, int h)
{
    for (int y = r; y < r + h; y++)
        for (int x = c; x < c + w; x++) used[y][x] = 1;
}

/* first fit, in order; then All apps at the right of the last row */
static int all_col, all_row;

static void pack(void)
{
    memset(used, 0, sizeof(used));
    int bottom = 0;
    for (int i = 0; i < npins; i++) {
        int w = SPAN[pins[i].size][0], h = SPAN[pins[i].size][1];
        bool placed = false;
        for (int r = 0; r < 96 && !placed; r++)
            for (int c = 0; c + w <= COLS && !placed; c++) {
                if (!fits(r, c, w, h)) continue;
                mark(r, c, w, h);
                pins[i].col = c;
                pins[i].row = r;
                if (r + h > bottom) bottom = r + h;
                placed = true;
            }
    }
    int r = bottom >= 2 ? bottom - 2 : 0;
    while (!fits(r, COLS - 6, 6, 2)) r++;
    all_col = COLS - 6;
    all_row = r;
}

/* ---------------------------------------------------------- live data --- */

static const char *weather_icon(int code, bool night)
{
    if (code == 0) return night ? "moon" : "sun";
    if (code <= 2) return night ? "cloud-moon" : "cloud-sun";
    if (code == 3) return "cloud";
    if (code == 45 || code == 48) return "cloud-fog";
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return "cloud-snow";
    if (code >= 95) return "cloud-lightning";
    return "cloud-rain";
}

static void set_hands(pin_t *p, const struct tm *tm)
{
    if (!p->hand[0]) return;
    double c = 36, mins = tm->tm_min, hrs = (tm->tm_hour % 12) + mins / 60.0;
    double am = mins / 60.0 * 2 * M_PI, ah = hrs / 12.0 * 2 * M_PI;
    p->hp[0][0].x = c; p->hp[0][0].y = c;
    p->hp[0][1].x = c + sin(ah) * 17; p->hp[0][1].y = c - cos(ah) * 17;
    p->hp[1][0].x = c; p->hp[1][0].y = c;
    p->hp[1][1].x = c + sin(am) * 26; p->hp[1][1].y = c - cos(am) * 26;
    lv_line_set_points(p->hand[0], p->hp[0], 2);
    lv_line_set_points(p->hand[1], p->hp[1], 2);
}

static void update_live(pin_t *p, bool force)
{
    char b[96];
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    bool clock_set = tm.tm_year + 1900 >= 2024;
    switch (p->app->live) {
    case LIVE_CLOCK:
        if (!force && tm.tm_min == p->minute) return;
        p->minute = tm.tm_min;
        if (clock_set) strftime(b, sizeof(b), "%H:%M", &tm); else snprintf(b, sizeof(b), "--:--");
        set_text(p->l[0], b);
        if (p->l[1]) {
            if (clock_set) strftime(b, sizeof(b), "%A, %e %B", &tm); else snprintf(b, sizeof(b), "Clock not set");
            set_text(p->l[1], b);
        }
        set_hands(p, &tm);
        break;
    case LIVE_CALENDAR:
        if (!force && tm.tm_min == p->minute) return;
        p->minute = tm.tm_min;
        snprintf(b, sizeof(b), "%d", tm.tm_mday);
        set_text(p->l[0], clock_set ? b : "-");
        if (p->l[1]) { strftime(b, sizeof(b), "%A", &tm); set_text(p->l[1], clock_set ? b : ""); }
        if (p->l[2]) { strftime(b, sizeof(b), "%B", &tm); set_text(p->l[2], clock_set ? b : ""); }
        break;
    case LIVE_WEATHER:
        if (!force && p->seq == weather.seq) return;
        p->seq = weather.seq;
        if (weather.have) {
            snprintf(b, sizeof(b), "%.0f", weather.temp);
            set_text(p->l[0], b);
            if (p->deg) { lv_obj_remove_flag(p->deg, LV_OBJ_FLAG_HIDDEN); lv_obj_align_to(p->deg, p->l[0], LV_ALIGN_OUT_RIGHT_TOP, 3, 8); }
            if (p->l[1]) set_text(p->l[1], weather_text(weather.code));
            if (p->wx_icon) lv_image_set_src(p->wx_icon, icon_dsc(weather_icon(weather.code, tm.tm_hour < 6 || tm.tm_hour >= 19), 44));
        } else {
            set_text(p->l[0], "--");
            if (p->deg) lv_obj_add_flag(p->deg, LV_OBJ_FLAG_HIDDEN);
            if (p->l[1]) set_text(p->l[1], weather.error[0] ? "No connection" : weather.configured ? "Updating..." : "Set a place");
        }
        break;
    case LIVE_MUSIC: {
        int v = sound_volume_get();
        unsigned s = music.seq * 131u + (unsigned)(v + 1);
        if (!force && p->seq == s) return;
        p->seq = s;
        if (music.playing >= 0) set_text(p->l[0], music.title[music.playing]);
        else set_text(p->l[0], music.n ? "Ready to play" : "No music yet");
        break;
    }
    default:
        break;
    }
}

/* ------------------------------------------------------------ content --- */

static void foot(lv_obj_t *t, const char *ic, const char *name)
{
    lv_obj_t *r = box(t);
    lv_obj_set_size(r, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 10, 0);
    icon_img(r, ic, 20, 0xffffff);
    label(r, F_LABEL, C_TEXT, name);
    lv_obj_align(r, LV_ALIGN_BOTTOM_LEFT, 0, 0);
}

static lv_obj_t *deg_ring(lv_obj_t *parent, int size)
{
    lv_obj_t *r = box(parent);
    lv_obj_set_size(r, size, size);
    lv_obj_set_style_radius(r, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(r, size > 10 ? 3 : 2, 0);
    lv_obj_set_style_border_color(r, lv_color_white(), 0);
    lv_obj_add_flag(r, LV_OBJ_FLAG_HIDDEN);
    return r;
}

static void fill(pin_t *p)
{
    lv_obj_t *t = p->obj;
    capp_t *a = p->app;
    tsize_t s = p->size;
    lv_obj_clean(t);
    memset(p->l, 0, sizeof(p->l));
    p->deg = p->wx_icon = p->hand[0] = p->hand[1] = NULL;
    p->seq = ~0u;
    p->minute = -1;
    lv_color_t c = lv_color_hex(appearance_tile_color(a->color));
    lv_obj_set_style_bg_color(t, lv_color_lighten(c, 30), 0);
    lv_obj_set_style_bg_grad_color(t, lv_color_darken(c, 40), 0);
    lv_obj_set_style_bg_grad_dir(t, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_pad_all(t, s == TS_SMALL ? 8 : 18, 0);

    if (s == TS_SMALL) {
        /* the design's small tiles: an icon over its name */
        lv_obj_t *ic = icon_img(t, a->icon, 28, 0xffffff);
        lv_obj_align(ic, LV_ALIGN_CENTER, 0, -11);
        lv_obj_t *n = label(t, F_BODY, C_TEXT, a->name);
        lv_obj_set_width(n, tile_w(s) - 12);
        lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
        lv_obj_align(n, LV_ALIGN_BOTTOM_MID, 0, -2);
        update_live(p, true);
        return;
    }
    switch (a->live) {
    case LIVE_CLOCK: {
        p->l[0] = label(t, s == TS_MEDIUM ? F_BIG : F_HUGE, C_TEXT, "");
        lv_obj_align(p->l[0], LV_ALIGN_TOP_LEFT, 0, -6);
        p->l[1] = label(t, F_LABEL, C_TEXT, "");
        lv_obj_align_to(p->l[1], p->l[0], LV_ALIGN_OUT_BOTTOM_LEFT, 0, 2);
        if (s != TS_MEDIUM) {
            /* the face: a ring and two hands, the minute's */
            lv_obj_t *f = box(t);
            lv_obj_set_size(f, 72, 72);
            lv_obj_set_style_radius(f, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_border_width(f, 3, 0);
            lv_obj_set_style_border_color(f, lv_color_white(), 0);
            lv_obj_set_style_border_opa(f, 170, 0);
            lv_obj_align(f, LV_ALIGN_RIGHT_MID, -6, -10);
            for (int k = 0; k < 2; k++) {
                p->hand[k] = lv_line_create(f);
                lv_obj_set_style_line_width(p->hand[k], k ? 3 : 4, 0);
                lv_obj_set_style_line_color(p->hand[k], lv_color_white(), 0);
                lv_obj_set_style_line_opa(p->hand[k], 200, 0);
                lv_obj_set_style_line_rounded(p->hand[k], true, 0);
                lv_obj_set_pos(p->hand[k], -3, -3);
            }
        }
        foot(t, "clock", a->name);
        break;
    }
    case LIVE_WEATHER:
        p->wx_icon = icon_img(t, "cloud-moon", 44, 0xffffff);
        lv_obj_align(p->wx_icon, LV_ALIGN_TOP_LEFT, 0, 2);
        p->l[0] = label(t, F_HUGE, C_TEXT, "--");
        lv_obj_align(p->l[0], LV_ALIGN_TOP_LEFT, s == TS_MEDIUM ? 0 : 118, s == TS_MEDIUM ? 48 : -6);
        p->deg = deg_ring(t, 14);
        p->l[1] = label(t, F_LABEL, C_TEXT, "");
        lv_obj_set_width(p->l[1], tile_w(s) - (s == TS_MEDIUM ? 36 : 154));
        lv_label_set_long_mode(p->l[1], LV_LABEL_LONG_DOT);
        lv_obj_align(p->l[1], LV_ALIGN_TOP_LEFT, s == TS_MEDIUM ? 0 : 118, s == TS_MEDIUM ? 104 : 54);
        if (s == TS_MEDIUM) lv_obj_add_flag(p->wx_icon, LV_OBJ_FLAG_HIDDEN);
        foot(t, "cloud", a->name);
        break;
    case LIVE_CALENDAR:
        p->l[1] = label(t, F_LABEL, C_TEXT, "");
        lv_obj_align(p->l[1], LV_ALIGN_TOP_LEFT, 0, -4);
        p->l[0] = label(t, F_BIG, C_TEXT, "");
        lv_obj_align(p->l[0], LV_ALIGN_TOP_LEFT, 0, 20);
        p->l[2] = label(t, F_LABEL, C_TEXT, "");
        lv_obj_align(p->l[2], LV_ALIGN_TOP_LEFT, 0, 70);
        foot(t, "calendar", a->name);
        break;
    case LIVE_AURA: {
        lv_obj_t *ring = box(t);
        lv_obj_set_size(ring, 64, 64);
        lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(ring, 5, 0);
        lv_obj_set_style_border_color(ring, lv_color_hex(0xe9e2ff), 0);
        lv_obj_align(ring, LV_ALIGN_TOP_LEFT, 0, 4);
        lv_obj_t *n = label(t, F_HEAD, C_TEXT, "AURA");
        lv_obj_align(n, LV_ALIGN_TOP_LEFT, 84, 4);
        lv_obj_t *d = label(t, F_BODY, 0xe6defe, "Your personal assistant");
        lv_obj_align(d, LV_ALIGN_TOP_LEFT, 84, 42);
        if (s != TS_MEDIUM) {
            lv_obj_t *w = icon_img(t, "audio-lines", 44, 0xffffff);
            lv_obj_set_style_image_opa(w, 150, 0);
            lv_obj_align(w, LV_ALIGN_TOP_RIGHT, 0, 12);
        }
        foot(t, "chevron-right", a->exec[0] ? "Ask me anything..." : "Ask me anything...");
        break;
    }
    case LIVE_MUSIC: {
        lv_obj_t *ic = icon_img(t, "music", 44, 0xffffff);
        lv_obj_align(ic, LV_ALIGN_TOP_LEFT, 0, 0);
        p->l[0] = label(t, F_LABEL, C_TEXT, "");
        lv_obj_set_width(p->l[0], tile_w(s) - 110);
        lv_label_set_long_mode(p->l[0], LV_LABEL_LONG_DOT);
        lv_obj_align(p->l[0], LV_ALIGN_TOP_LEFT, 0, 60);
        lv_obj_t *w = icon_img(t, "audio-lines", 44, 0xffffff);
        lv_obj_set_style_image_opa(w, 120, 0);
        lv_obj_align(w, LV_ALIGN_RIGHT_MID, 0, 12);
        foot(t, "play", a->name);
        break;
    }
    default: {
        lv_obj_t *ic = icon_img(t, a->icon, 44, 0xffffff);
        lv_obj_align(ic, LV_ALIGN_TOP_LEFT, 0, 0);
        foot(t, a->icon, a->name);
        break;
    }
    }
    update_live(p, true);
}

/* ------------------------------------------------------------ editing --- */

static int find_pin(lv_obj_t *o)
{
    for (int i = 0; i < npins; i++) if (pins[i].obj == o) return i;
    return -1;
}

static void place_edit_buttons(void)
{
    if (!editing || sel < 0 || dragging) {
        lv_obj_add_flag(btn_unpin, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(btn_resize, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    pin_t *p = &pins[sel];
    int x = lv_obj_get_x(p->obj), y = lv_obj_get_y(p->obj), w = tile_w(p->size), h = tile_h(p->size);
    lv_obj_set_pos(btn_unpin, x + w - 22, y - 14);
    lv_obj_set_pos(btn_resize, x + w - 22, y + h - 22);
    lv_obj_remove_flag(btn_unpin, LV_OBJ_FLAG_HIDDEN);
    if (p->app->sizes & ~TS_BIT(p->size)) lv_obj_remove_flag(btn_resize, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(btn_resize, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(btn_unpin);
    lv_obj_move_foreground(btn_resize);
}

static void style_tiles(void)
{
    for (int i = 0; i < npins; i++) {
        lv_obj_t *t = pins[i].obj;
        bool chosen = editing && i == sel;
        bool store = !strcmp(pins[i].id, "store");
        /* while the grid scrolls, opaque: the blend over the wallpaper is a
         * fifth of a frame, and scrolling redraws everything (bench.sh:
         * 15.9 ms a frame translucent, 13.1 opaque, max 16.1) */
        lv_obj_set_style_bg_opa(t, editing && !chosen ? 130 : scrolling ? LV_OPA_COVER : TILE_OPA, 0);
        lv_obj_set_style_border_width(t, chosen ? 3 : store ? 2 : 1, 0);
        lv_obj_set_style_border_color(t, lv_color_hex(chosen ? 0xffffff : store ? 0xd9ccff : 0xffffff), 0);
        lv_obj_set_style_border_opa(t, chosen || store ? LV_OPA_COVER : 46, 0);
    }
    place_edit_buttons();
}

static void place(pin_t *p)
{
    lv_obj_set_pos(p->obj, col_x(p->col) - MX, row_y(p->row));
    lv_obj_set_size(p->obj, tile_w(p->size), tile_h(p->size));
}

static void place_all(void)
{
    lv_obj_set_pos(all_tile, col_x(all_col) - MX, row_y(all_row));
    lv_obj_set_size(all_tile, span_w(6), span_h(2));
}

static void relayout(void)
{
    pack();
    for (int i = 0; i < npins; i++) {
        pin_t *p = &pins[i];
        bool resized = lv_obj_get_width(p->obj) != tile_w(p->size) || lv_obj_get_height(p->obj) != tile_h(p->size);
        place(p);
        if (resized) fill(p);
    }
    place_all();
    lv_obj_update_layout(grid);
    style_tiles();
}

static void set_editing(bool on)
{
    editing = on;
    if (!on) sel = -1;
    lv_obj_t *norm[] = {btn_aura, btn_bell, btn_apps};
    for (int i = 0; i < 3; i++) {
        if (on) lv_obj_add_flag(norm[i], LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(norm[i], LV_OBJ_FLAG_HIDDEN);
    }
    if (on) { lv_obj_remove_flag(btn_done, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(edit_hint, LV_OBJ_FLAG_HIDDEN); }
    else    { lv_obj_add_flag(btn_done, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(edit_hint, LV_OBJ_FLAG_HIDDEN); }
    lv_obj_add_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
    style_tiles();
    if (!on) save();
}

/* the dragged tile takes the place of the one it is dropped on, else of the
 * nearest; below everything, the end */
static void drop(int i)
{
    pin_t *p = &pins[i];
    int cx = lv_obj_get_x(p->obj) + tile_w(p->size) / 2, cy = lv_obj_get_y(p->obj) + tile_h(p->size) / 2;
    int target = i, best = -1, bottom = 0;
    long best_d = 0;
    for (int j = 0; j < npins; j++) {
        if (j == i) continue;
        int x = col_x(pins[j].col) - MX, y = row_y(pins[j].row), w = tile_w(pins[j].size), h = tile_h(pins[j].size);
        if (y + h > bottom) bottom = y + h;
        if (cx >= x && cx < x + w && cy >= y && cy < y + h) { best = j; break; }
        long dx = cx - (x + w / 2), dy = cy - (y + h / 2), d = dx * dx + dy * dy;
        if (best < 0 || d < best_d) { best = j; best_d = d; }
    }
    if (best >= 0) target = best;
    if (cy > bottom) target = npins - 1;
    pin_t tmp = pins[i];
    if (target > i) memmove(&pins[i], &pins[i + 1], (target - i) * sizeof(pin_t));
    else if (target < i) memmove(&pins[target + 1], &pins[target], (i - target) * sizeof(pin_t));
    pins[target] = tmp;
    sel = target;
    relayout();
    save();
}

static void on_tile(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    lv_obj_t *o = lv_event_get_current_target_obj(e);
    int i = find_pin(o);
    if (i < 0) return;
    lv_indev_t *in = lv_indev_active();
    switch (c) {
    case LV_EVENT_LONG_PRESSED:
        if (!editing) { sel = i; set_editing(true); suppress_click = true; }
        break;
    case LV_EVENT_PRESSED:
        if (editing && i == sel) {
            dragging = true;
            drag_moved = 0;
            lv_obj_remove_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_move_foreground(o);
            place_edit_buttons();
        }
        break;
    case LV_EVENT_PRESSING:
        if (dragging && in) {
            lv_point_t v;
            lv_indev_get_vect(in, &v);
            if (v.x || v.y) {
                lv_obj_set_pos(o, lv_obj_get_x(o) + v.x, lv_obj_get_y(o) + v.y);
                drag_moved += abs(v.x) + abs(v.y);
            }
        }
        break;
    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST:
        if (dragging) {
            dragging = false;
            lv_obj_add_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
            if (drag_moved > 12) { suppress_click = true; drop(i); }
            else relayout();
        }
        break;
    case LV_EVENT_CLICKED:
        if (suppress_click) { suppress_click = false; break; }
        if (in && lv_indev_get_scroll_obj(in)) break;
        if (editing) { sel = i; style_tiles(); }
        else apps_launch(pins[i].app);
        break;
    default:
        break;
    }
}

static lv_obj_t *make_tile(pin_t *p)
{
    lv_obj_t *t = box(grid);
    lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(t, R_TILE, 0);
    lv_obj_set_style_bg_opa(t, TILE_OPA, 0);
    lv_obj_set_style_bg_opa(t, 170, LV_STATE_PRESSED);
    lv_obj_add_event_cb(t, on_tile, LV_EVENT_ALL, NULL);
    p->obj = t;
    return t;
}

static void rebuild(void)
{
    for (int i = 0; i < npins; i++) if (pins[i].obj) { lv_obj_delete(pins[i].obj); pins[i].obj = NULL; }
    for (int i = 0; i < npins; i++) make_tile(&pins[i]);
    pack();
    for (int i = 0; i < npins; i++) { place(&pins[i]); fill(&pins[i]); }
    place_all();
    lv_obj_move_foreground(btn_unpin);
    lv_obj_move_foreground(btn_resize);
    style_tiles();
}

static void on_unpin(lv_event_t *e)
{
    if (sel < 0) return;
    lv_obj_delete(pins[sel].obj);
    memmove(&pins[sel], &pins[sel + 1], (npins - sel - 1) * sizeof(pin_t));
    npins--;
    sel = -1;
    relayout();
    save();
}

static void on_resize(lv_event_t *e)
{
    if (sel < 0) return;
    pin_t *p = &pins[sel];
    for (int k = 1; k <= TS_COUNT; k++) {
        tsize_t s = (p->size + k) % TS_COUNT;
        if (p->app->sizes & TS_BIT(s)) { p->size = s; break; }
    }
    relayout();
    save();
}

static void on_scroll(lv_event_t *e)
{
    bool s = lv_event_get_code(e) == LV_EVENT_SCROLL_BEGIN;
    if (s == scrolling) return;
    scrolling = s;
    for (int i = 0; i < npins; i++)
        if (!editing) lv_obj_set_style_bg_opa(pins[i].obj, s ? LV_OPA_COVER : TILE_OPA, 0);
}

static void on_grid(lv_event_t *e)
{
    if (lv_event_get_target_obj(e) == grid && editing) set_editing(false);
}

/* -------------------------------------------------------------- public --- */

bool start_is_pinned(const char *id)
{
    for (int i = 0; i < npins; i++) if (!strcmp(pins[i].id, id)) return true;
    return false;
}

void start_pin(const char *id)
{
    capp_t *a = apps_find(id);
    if (!a || start_is_pinned(id)) return;
    add_pin(a, a->def_size);
    make_tile(&pins[npins - 1]);
    relayout();
    fill(&pins[npins - 1]);
    style_tiles();
    save();
}

void start_unpin(const char *id)
{
    for (int i = 0; i < npins; i++)
        if (!strcmp(pins[i].id, id)) {
            lv_obj_delete(pins[i].obj);
            memmove(&pins[i], &pins[i + 1], (npins - i - 1) * sizeof(pin_t));
            npins--;
            if (sel >= npins) sel = -1;
            relayout();
            save();
            return;
        }
}

/* Settings > Wallpaper changed something: the picture, then the tiles */
void start_appearance_changed(void)
{
    if (!scr) return;
    const lv_image_dsc_t *wp = wallpaper_get();
    if (wp) lv_image_cache_drop(wp);
    if (wp) { lv_image_set_src(wall, wp); lv_obj_remove_flag(wall, LV_OBJ_FLAG_HIDDEN); }
    else lv_obj_add_flag(wall, LV_OBJ_FLAG_HIDDEN);
    TILE_OPA = appearance_tile_opa();
    rebuild();
}

void start_apps_changed(void)
{
    /* the table moved: the same tiles, by id; an app that is gone, unpinned */
    int k = 0;
    for (int i = 0; i < npins; i++) {
        capp_t *a = apps_find(pins[i].id);
        if (!a) { lv_obj_delete(pins[i].obj); continue; }
        pins[k] = pins[i];
        pins[k].app = a;
        k++;
    }
    npins = k;
    sel = -1;
    rebuild();
    save();
}

void start_reset(void)
{
    unlink(START_CONF);
    if (editing) set_editing(false);
    for (int i = 0; i < npins; i++) if (pins[i].obj) lv_obj_delete(pins[i].obj);
    npins = 0;
    defaults();
    rebuild();
    save();
}

void start_set_editing(bool on)
{
    if (on && sel < 0 && npins) sel = 0;
    set_editing(on);
}

/* -------------------------------------------------------------- header --- */

static void on_aura(lv_event_t *e) { apps_launch(apps_find("aura")); }
static void on_apps(lv_event_t *e) { ui_show_drawer(); }
static void on_bell(lv_event_t *e) { ui_show_notifications(); }
static void on_done(lv_event_t *e) { set_editing(false); }
static void on_all(lv_event_t *e) { if (!editing) ui_show_drawer(); }

static lv_obj_t *outline_pill(lv_obj_t *parent, int h, uint32_t border, int bw, lv_event_cb_t cb)
{
    lv_obj_t *b = box(parent);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(b, LV_SIZE_CONTENT, h);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(b, 150, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x07050f), 0);
    lv_obj_set_style_bg_opa(b, 230, LV_STATE_PRESSED);
    lv_obj_set_style_border_width(b, bw, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(border), 0);
    lv_obj_set_style_pad_hor(b, 18, 0);
    lv_obj_set_style_pad_column(b, 10, 0);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_ext_click_area(b, 6);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}

static void tick(lv_timer_t *t)
{
    char b[96];
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    bool clock_set = tm.tm_year + 1900 >= 2024;
    if (clock_set) strftime(b, sizeof(b), "%H:%M", &tm); else snprintf(b, sizeof(b), "--:--");
    set_text(st_time, b);
    const sys_battery_t *bt = &stats.bat;
    bool charging = bt->charger_online && strcmp(bt->status, "Discharging");
    snprintf(b, sizeof(b), bt->present ? "%d%%" : " ", bt->capacity);
    set_text(st_bat, b);
    lv_image_set_src(st_bat_ic, icon_dsc(charging ? "battery-charging" : bt->capacity >= 60 ? "battery-full"
                                         : bt->capacity >= 25 ? "battery-medium" : "battery-low", 28));
    bool usb = false, wl = stats.wifi_ssid[0] != 0;
    for (int i = 0; i < stats.net.n; i++)
        if (!strncmp(stats.net.ifs[i].name, "usb", 3) && stats.net.ifs[i].up && stats.net.ifs[i].ipv4[0]) usb = true;
    if (wl) { lv_image_set_src(st_net, icon_dsc("wifi", 28)); lv_obj_remove_flag(st_net, LV_OBJ_FLAG_HIDDEN); }
    else if (usb) { lv_image_set_src(st_net, icon_dsc("usb", 28)); lv_obj_remove_flag(st_net, LV_OBJ_FLAG_HIDDEN); }
    else lv_obj_add_flag(st_net, LV_OBJ_FLAG_HIDDEN);
    const char *g = !clock_set ? "Welcome." : tm.tm_hour < 5 ? "Good night." : tm.tm_hour < 12 ? "Good morning."
                    : tm.tm_hour < 18 ? "Good afternoon." : "Good evening.";
    set_text(greet, g);
    if (clock_set) strftime(b, sizeof(b), "%A, %e %B", &tm); else snprintf(b, sizeof(b), " ");
    set_text(date_lbl, b);
    if (notify_unread()) lv_obj_remove_flag(bell_dot, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(bell_dot, LV_OBJ_FLAG_HIDDEN);
    if (lv_screen_active() == scr && !dragging)
        for (int i = 0; i < npins; i++) update_live(&pins[i], false);
    static int vol_poll;
    if (++vol_poll % 5 == 0) sound_refresh();
}

static lv_obj_t *round_btn(const char *ic, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_button_create(grid);
    lv_obj_set_size(b, 40, 40);
    lv_obj_add_flag(b, LV_OBJ_FLAG_IGNORE_LAYOUT | LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x15121f), 0);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_border_color(b, lv_color_white(), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_ext_click_area(b, 10);
    lv_obj_center(icon_img(b, ic, 20, C_TEXT));
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}

static void build(void)
{
    W = lv_display_get_horizontal_resolution(NULL);
    H = lv_display_get_vertical_resolution(NULL);
    CU = (W - 2 * MX - (COLS - 1) * CG) / (double)COLS;
    TILE_OPA = appearance_tile_opa();
    scr = theme_screen();

    wall = lv_image_create(scr);
    lv_obj_set_pos(wall, 0, 0);
    lv_obj_remove_flag(wall, LV_OBJ_FLAG_CLICKABLE);
    const lv_image_dsc_t *wp = wallpaper_get();
    if (wp) lv_image_set_src(wall, wp);
    else lv_obj_add_flag(wall, LV_OBJ_FLAG_HIDDEN);

    /* the mark, the name and the version */
    lv_obj_t *wm = wordmark(scr);
    lv_obj_set_pos(wm, MX - 4, 8);
    lv_obj_t *ver = label(scr, F_BODY, C_TEXT, "v0.3");
    lv_obj_set_style_border_width(ver, 2, 0);
    lv_obj_set_style_border_color(ver, lv_color_hex(0xd7d0f0), 0);
    lv_obj_set_style_radius(ver, 8, 0);
    lv_obj_set_style_pad_hor(ver, 8, 0);
    lv_obj_set_style_pad_ver(ver, 1, 0);
    lv_obj_update_layout(wm);
    lv_obj_align_to(ver, wm, LV_ALIGN_OUT_RIGHT_MID, 14, 2);

    /* the status: connectivity, battery, a rule, the time */
    st_time = label(scr, F_LABEL, C_TEXT, "--:--");
    lv_obj_align(st_time, LV_ALIGN_TOP_RIGHT, -MX, 18);
    lv_obj_t *rule = box(scr);
    lv_obj_set_size(rule, 2, 26);
    lv_obj_set_style_bg_opa(rule, 180, 0);
    lv_obj_set_style_bg_color(rule, lv_color_white(), 0);
    lv_obj_align(rule, LV_ALIGN_TOP_RIGHT, -MX - 78, 17);
    st_bat = label(scr, F_BODY, C_TEXT, "");
    lv_obj_set_width(st_bat, 44);
    lv_obj_set_style_text_align(st_bat, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(st_bat, LV_ALIGN_TOP_RIGHT, -MX - 92, 21);
    st_bat_ic = icon_img(scr, "battery-full", 28, C_TEXT);
    lv_obj_align(st_bat_ic, LV_ALIGN_TOP_RIGHT, -MX - 140, 16);
    st_net = icon_img(scr, "wifi", 28, C_TEXT);
    lv_obj_align(st_net, LV_ALIGN_TOP_RIGHT, -MX - 182, 15);

    greet = label(scr, F_HEAD, C_TEXT, "Welcome.");
    lv_obj_set_pos(greet, MX, 58);
    date_lbl = label(scr, F_LABEL, 0xe8e4f6, "");
    lv_obj_set_pos(date_lbl, MX + 1, 94);

    /* AURA, the bell, All apps */
    btn_apps = outline_pill(scr, 46, 0xd7d0f0, 2, on_apps);
    icon_img(btn_apps, "layout-grid", 20, C_TEXT);
    label(btn_apps, F_BODY, C_TEXT, "All apps");
    lv_obj_align(btn_apps, LV_ALIGN_TOP_RIGHT, -MX, 64);
    btn_bell = outline_pill(scr, 46, 0xd7d0f0, 2, on_bell);
    lv_obj_set_width(btn_bell, 46);
    lv_obj_set_style_pad_hor(btn_bell, 0, 0);
    icon_img(btn_bell, "bell", 20, C_TEXT);
    bell_dot = box(btn_bell);
    lv_obj_add_flag(bell_dot, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_size(bell_dot, 12, 12);
    lv_obj_set_style_radius(bell_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(bell_dot, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(bell_dot, lv_color_hex(C_ACCENT_2), 0);
    lv_obj_align(bell_dot, LV_ALIGN_TOP_RIGHT, -6, 4);
    lv_obj_update_layout(btn_apps);
    lv_obj_align_to(btn_bell, btn_apps, LV_ALIGN_OUT_LEFT_MID, -14, 0);
    btn_aura = outline_pill(scr, 46, 0x9b7bff, 3, on_aura);
    lv_obj_t *ring = box(btn_aura);
    lv_obj_set_size(ring, 24, 24);
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(ring, 3, 0);
    lv_obj_set_style_border_color(ring, lv_color_hex(0xd9ccff), 0);
    label(btn_aura, F_LABEL, C_TEXT, "AURA");
    lv_obj_align_to(btn_aura, btn_bell, LV_ALIGN_OUT_LEFT_MID, -14, 0);
    btn_done = pill_icon_button(scr, "circle-check", "Done", C_ACCENT, on_done, NULL);
    lv_obj_align(btn_done, LV_ALIGN_TOP_RIGHT, -MX, 64);
    lv_obj_add_flag(btn_done, LV_OBJ_FLAG_HIDDEN);
    edit_hint = label(scr, F_SMALL, C_TEXT, "Drag the chosen tile to move it.  Tap another to choose it.");
    lv_obj_align_to(edit_hint, btn_done, LV_ALIGN_OUT_LEFT_MID, -20, 0);
    lv_obj_add_flag(edit_hint, LV_OBJ_FLAG_HIDDEN);

    /* the tiles */
    grid = lv_obj_create(scr);
    lv_obj_remove_style_all(grid);
    lv_obj_set_pos(grid, 0, GRID_Y - 14);
    lv_obj_set_size(grid, W, H - GRID_Y + 14);
    lv_obj_set_style_pad_top(grid, 14, 0);
    lv_obj_set_style_pad_left(grid, MX, 0);
    lv_obj_set_style_pad_bottom(grid, 30, 0);
    lv_obj_set_scroll_dir(grid, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(grid, LV_SCROLLBAR_MODE_ACTIVE);
    lv_obj_add_event_cb(grid, on_grid, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(grid, on_scroll, LV_EVENT_SCROLL_BEGIN, NULL);
    lv_obj_add_event_cb(grid, on_scroll, LV_EVENT_SCROLL_END, NULL);

    all_tile = box(grid);
    lv_obj_add_flag(all_tile, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(all_tile, R_TILE, 0);
    lv_obj_set_style_bg_opa(all_tile, 175, 0);
    lv_obj_set_style_bg_color(all_tile, lv_color_hex(0x0b0915), 0);
    lv_obj_set_style_bg_opa(all_tile, 235, LV_STATE_PRESSED);
    lv_obj_set_style_border_width(all_tile, 2, 0);
    lv_obj_set_style_border_color(all_tile, lv_color_hex(0x8f88a8), 0);
    lv_obj_set_style_pad_hor(all_tile, 20, 0);
    lv_obj_add_event_cb(all_tile, on_all, LV_EVENT_CLICKED, NULL);
    lv_obj_align(icon_img(all_tile, "layout-grid", 28, C_TEXT), LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_align(label(all_tile, F_LABEL, C_TEXT, "All apps"), LV_ALIGN_LEFT_MID, 46, 0);
    lv_obj_align(icon_img(all_tile, "chevron-right", 20, C_TEXT), LV_ALIGN_RIGHT_MID, 0, 0);

    btn_unpin = round_btn("x", on_unpin);
    btn_resize = round_btn("maximize-2", on_resize);

    load();
    rebuild();
    lv_timer_t *t = lv_timer_create(tick, 1000, NULL);
    tick(t);
}

void ui_show_start(void)
{
    admin_lock();       /* back home: whatever was unlocked is closed */
    appearance_transfer_stop();     /* and the Wi-Fi transfer page */
    if (lv_screen_active() != scr)
        lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_MOVE_RIGHT, app_anim_ms(200), 0, false);
}

/* from the boot splash's black: Start fades in */
static void fade_opa(void *o, int32_t v) { lv_obj_set_style_bg_opa(o, (lv_opa_t)v, 0); }
static void fade_done(lv_anim_t *a) { lv_obj_delete(a->var); }

void ui_fade_in(void)
{
    lv_obj_t *k = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(k);
    lv_obj_set_size(k, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(k, lv_color_hex(0), 0);
    lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, k);
    lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_TRANSP);
    lv_anim_set_duration(&a, app_anim_ms(450));
    lv_anim_set_exec_cb(&a, fade_opa);
    lv_anim_set_completed_cb(&a, fade_done);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

void ui_demo_step(void)
{
    if (lv_screen_active() != scr) { ui_show_start(); return; }
    demo_dir = !demo_dir;
    lv_obj_scroll_to_y(grid, demo_dir ? 300 : 0, LV_ANIM_ON);
}

void ui_create(void)
{
    theme_init();
    apps_init();
    stats_start();
    sound_refresh();
    live_init();
    notify_start();
    appearance_init();
    aura_engine_init();
    build();
    lv_screen_load(scr);
}

/*
 * A control FIFO, /run/cascadia-ui.ctl (root only), for scripted tests and
 * remote use over ssh -- one command a line:
 *
 *   open start|apps|games|recents|store|store-games|settings|system|wifi|clock|
 *        calendar|weather|music|aura|
 *        calibrate|touchtest
 *   launch ID                an app by its id (apps.c, or a manifest's name)
 *   edit on|off              customising Start
 *   reset-start              Start's default layout
 *   weather-place NAME       the first match for NAME, saved (it is then fetched)
 *   weather-search Q         the Weather app's search, with Q
 *   weather-pick N           its Nth result, saved
 *   overlay on|off
 *   tap X Y                  a press and a release at X,Y, through LVGL's input
 *   longpress X Y            held 700 ms, then released
 *   swipe X1 Y1 X2 Y2        a drag from one point to the other in 200 ms
 *   home 1|0                 Home down / up (p105-keys sends these: it holds the
 *                            buttons, hal/keys.h)
 *   home single|double|long|triple   a whole gesture, for tests
 *   store-app ID             an app's page in Slate Store
 *   aura TEXT | aura-listen  a request to AURA, typed; or its microphone
 *   wallpaper-url URL        Settings > Wallpaper's download, with this address
 *   wallpaper-preview PATH   a picture in the wallpaper preview
 *   type TEXT | enter        into the administrator dialog's field (tests; the
 *                            FIFO is root's only, as the password itself is)
 *   quit
 *
 * tap and swipe go through the same pointer device as the touchscreen (they
 * set what its read callback reports), so they exercise LVGL's hit-testing,
 * clicks and gestures, not the kernel driver.
 */
#include "app.h"
#include "ctl.h"
#include "ui/apps.h"
#include "ui/live.h"
#include "ui/ui.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CTL_PATH "/run/cascadia-ui.ctl"

static int fd = -1;
static char buf[512];
static int len;

/* a synthetic gesture in progress */
static int g_x1, g_y1, g_x2, g_y2, g_steps, g_step, g_hold;
static lv_timer_t *g_timer;

static void gesture_tick(lv_timer_t *t)
{
    if (g_hold > 0) {
        /* held still: the same point again */
        app.touch.x = g_x1;
        app.touch.y = g_y1;
        app.touch.down = true;
        g_hold--;
    } else if (g_step <= g_steps) {
        app.touch.x = g_x1 + (g_x2 - g_x1) * g_step / (g_steps ? g_steps : 1);
        app.touch.y = g_y1 + (g_y2 - g_y1) * g_step / (g_steps ? g_steps : 1);
        app.touch.down = true;
        g_step++;
    } else {
        app.touch.down = false;
        lv_timer_pause(g_timer);
    }
    metrics_touch_event(app_now_us());
    lv_timer_resume(lv_indev_get_read_timer(app.indev));
    lv_indev_read(app.indev);
}

static void gesture(int x1, int y1, int x2, int y2, int steps, int hold)
{
    g_x1 = x1; g_y1 = y1; g_x2 = x2; g_y2 = y2;
    g_steps = steps;
    g_hold = hold;
    g_step = 0;
    if (!g_timer) g_timer = lv_timer_create(gesture_tick, 20, NULL);
    lv_timer_resume(g_timer);
    lv_timer_reset(g_timer);
    gesture_tick(g_timer);
}

int ctl_open(void)
{
    struct stat st;
    if (lstat(CTL_PATH, &st) == 0 && !S_ISFIFO(st.st_mode)) unlink(CTL_PATH);
    if (mkfifo(CTL_PATH, 0600) < 0 && errno != EEXIST) return -1;
    chmod(CTL_PATH, 0600);
    /* read and write: never sees EOF when a writer closes */
    fd = open(CTL_PATH, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    return fd;
}

void ctl_close(void)
{
    if (fd >= 0) close(fd);
    fd = -1;
    unlink(CTL_PATH);
}

int ctl_fd(void) { return fd; }

static void run(char *line)
{
    int a, b, c, d;
    char w[32];
    printf("ctl: %s\n", strncmp(line, "type ", 5) ? line : "type (hidden)");
    if (sscanf(line, "tap %d %d", &a, &b) == 2) gesture(a, b, a, b, 3, 0);
    else if (sscanf(line, "longpress %d %d", &a, &b) == 2) gesture(a, b, a, b, 1, 35);
    else if (sscanf(line, "swipe %d %d %d %d", &a, &b, &c, &d) == 4) gesture(a, b, c, d, 10, 0);
    else if (sscanf(line, "overlay %31s", w) == 1) overlay_set(!strcmp(w, "on"));
    else if (sscanf(line, "edit %31s", w) == 1) start_set_editing(!strcmp(w, "on"));
    else if (!strcmp(line, "reset-start")) start_reset();
    else if (sscanf(line, "store-app %31s", w) == 1) ui_show_store_app(w);
    else if (!strncmp(line, "aura ", 5)) aura_ui_ask(line + 5);
    else if (!strcmp(line, "aura-listen")) aura_ui_listen();
    else if (!strncmp(line, "wallpaper-url ", 14)) wallpaper_ui_url(line + 14);
    else if (!strncmp(line, "wallpaper-preview ", 18)) ui_wallpaper_preview(WP_IMAGE, line + 18);
    else if (!strncmp(line, "type ", 5) || !strcmp(line, "enter")) {
        if (!admin_ui_type(line[0] == 't' ? line + 5 : "", line[0] == 'e')) printf("ctl: no dialog to type into\n");
    }
    else if (!strcmp(line, "home 1") || !strcmp(line, "home 0")) keys_home(&app.keys, line[5] == '1', app_now_us());
    else if (sscanf(line, "home %31s", w) == 1) {
        home_action_t h = !strcmp(w, "single") ? HOME_SINGLE : !strcmp(w, "double") ? HOME_DOUBLE
                        : !strcmp(w, "long") ? HOME_LONG : !strcmp(w, "triple") ? HOME_TRIPLE : HOME_NONE;
        if (h != HOME_NONE) ui_home_button(h); else printf("ctl: home 1|0|single|double|long|triple\n");
    }
    else if (!strncmp(line, "weather-place ", 14)) weather_set_place(line + 14);
    else if (!strncmp(line, "weather-search ", 15)) weather_ui_search(line + 15);
    else if (sscanf(line, "weather-pick %d", &a) == 1) weather_ui_pick(a);
    else if (sscanf(line, "launch %31s", w) == 1) {
        capp_t *ap = apps_find(w);
        if (ap) apps_launch(ap); else printf("ctl: no app '%s'\n", w);
    } else if (sscanf(line, "open %31s", w) == 1) {
        if (!strcmp(w, "start") || !strcmp(w, "dashboard")) ui_show_start();
        else if (!strcmp(w, "apps")) ui_show_drawer();
        else if (!strcmp(w, "games")) ui_show_games();
        else if (!strcmp(w, "wallpaper")) ui_show_wallpaper();
        else if (!strcmp(w, "photos")) ui_show_photos();
        else if (!strcmp(w, "files")) ui_show_files();
        else if (!strcmp(w, "recents")) ui_show_recents();
        else if (!strcmp(w, "store")) ui_show_store();
        else if (!strcmp(w, "store-games")) ui_show_store_games();
        else if (!strcmp(w, "settings")) ui_show_settings();
        else if (!strcmp(w, "system")) ui_show_sysinfo();
        else if (!strcmp(w, "wifi")) ui_show_wifi();
        else if (!strcmp(w, "clock")) ui_show_clock();
        else if (!strcmp(w, "calendar")) ui_show_calendar();
        else if (!strcmp(w, "weather")) ui_show_weather();
        else if (!strcmp(w, "music")) ui_show_music();
        else if (!strcmp(w, "aura")) ui_show_aura();
        else if (!strcmp(w, "calibrate")) ui_show_calibration();
        else if (!strcmp(w, "touchtest")) ui_show_touch_test();
        else printf("ctl: no screen '%s'\n", w);
    } else if (!strcmp(line, "quit")) app_quit("ctl quit");
    else printf("ctl: unknown command\n");
}

void ctl_poll(void)
{
    if (fd < 0) return;
    for (;;) {
        ssize_t r = read(fd, buf + len, sizeof(buf) - 1 - len);
        if (r <= 0) break;
        len += (int)r;
        char *nl;
        while ((nl = memchr(buf, '\n', len))) {
            *nl = 0;
            if (nl > buf && nl[-1] == '\r') nl[-1] = 0;
            if (buf[0]) run(buf);
            int used = (int)(nl - buf) + 1;
            memmove(buf, nl + 1, len - used);
            len -= used;
        }
        if (len >= (int)sizeof(buf) - 1) len = 0;   /* a line too long: dropped */
    }
}

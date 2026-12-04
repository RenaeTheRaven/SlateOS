/*
 * Cascadia UI -- a touch-first shell on the Linux framebuffer, drawn by LVGL
 * in software.
 *
 *   cascadia-ui                    run (normally through cascadia-ui-session)
 *   cascadia-ui --probe            what it would use, then exit: nothing drawn
 *   cascadia-ui --restore-console  give the text console back (after a crash)
 *
 *   --fb PATH        framebuffer (default /dev/fb0)
 *   --touch PATH     touchscreen (default: found by its capabilities)
 *   --cal FILE       touch calibration (default /etc/cascadia-ui/touch.conf)
 *   --no-grab        do not take the touchscreen for itself
 *   --demo           switch tabs every 2 s by itself (for measurements)
 *
 * Leaving it, always back to the console: Exit in the dock or the settings,
 * Home pressed three times, SIGTERM/SIGINT/SIGHUP.  A crash gives the console
 * back from its signal handler; cascadia-ui-session does it again after any
 * exit, and starts fbkeyboard again.
 *
 * SIGUSR1: the next tab.  SIGUSR2: demo mode on/off.  /run/cascadia-ui.ctl
 * takes commands (ctl.c).
 */
#include "app.h"
#include "ctl.h"
#include "hal/vt.h"
#include "sys/proc.h"
#include "ui/apps.h"
#include "ui/ui.h"

#include <dirent.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#ifndef CASCADIA_VERSION
#define CASCADIA_VERSION "dev"
#endif

app_t app;
static volatile sig_atomic_t sig_quit, sig_next_tab, sig_demo;
static char quit_reason[64];
static const char *fb_path = "/dev/fb0";
static const char *touch_path;
static bool grab = true, demo;
void metrics_flushed(unsigned long px);

uint64_t app_now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + ts.tv_nsec / 1000;
}

/* the boot splash still running (its comm is slate-splash) */
static bool splash_running(void)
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
        found = !strcmp(c, "slate-splash");
    }
    if (d) closedir(d);
    return found;
}

static uint32_t tick_ms(void) { return (uint32_t)(app_now_us() / 1000); }

uint32_t app_anim_ms(uint32_t ms) { return app.reduce_motion ? 0 : ms; }

void app_quit(const char *why)
{
    if (!app.quit) snprintf(quit_reason, sizeof(quit_reason), "%s", why);
    app.quit = 1;
}

static void on_signal(int s)
{
    if (s == SIGUSR1) sig_next_tab = 1;
    else if (s == SIGUSR2) sig_demo = 1;
    else sig_quit = s;
}

/* A crash: the console back before dying, so the glass is never left dead. */
static void on_crash(int s)
{
    vt_give_back();
    signal(s, SIG_DFL);
    raise(s);
}

void app_suspend(void)
{
    /* the app draws now: LVGL keeps running, its frames go nowhere */
    app.suspended = true;
    if (grab) touch_grab(&app.touch, false);
    app.touch.down = false;
    printf("cascadia-ui: an app has the screen\n");
}

void app_resume(void)
{
    app.suspended = false;
    if (grab && app.have_touch) touch_grab(&app.touch, true);
    /* an app that leaves gives the console back to text (Doom does, on
     * SIGTERM): take it again, or the kernel's messages draw over the UI */
    vt_take();
    /* everything again: the app left the screen as it pleased */
    lv_obj_invalidate(lv_screen_active());
    printf("cascadia-ui: the screen is back\n");
}

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    if (app.suspended) { lv_display_flush_ready(d); return; }
    int w = lv_area_get_width(a);
    int stride = lv_draw_buf_width_to_stride(w, lv_display_get_color_format(d));
    uint64_t t0 = app_now_us();
    fb_blit(&app.fb, a->x1, a->y1, a->x2, a->y2, px, stride);
    app.m.flush_us += app_now_us() - t0;
    metrics_flushed((unsigned long)w * lv_area_get_height(a));
    lv_display_flush_ready(d);
}

static void touch_read_cb(lv_indev_t *in, lv_indev_data_t *data)
{
    static int idle_reads;
    data->point.x = app.touch.x;
    data->point.y = app.touch.y;
    data->state = app.touch.down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    /* Up, and LVGL has seen it a few times: stop reading until the next
     * report, so an untouched screen costs no wake-ups at all. */
    if (!app.touch.down) {
        if (++idle_reads > 3) {
            lv_timer_pause(lv_indev_get_read_timer(in));
            idle_reads = 0;
        }
    } else {
        idle_reads = 0;
    }
}

static int probe(void)
{
    char err[256];
    fb_t fb;
    int rc = 0;
    printf("cascadia-ui %s, LVGL %d.%d.%d\n", CASCADIA_VERSION, LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR,
           LVGL_VERSION_PATCH);
    if (fb_open(&fb, fb_path, err, sizeof(err)) == 0) {
        printf("framebuffer: %s \"%s\" %dx%d, %d bpp, stride %d, %s (R %d/%d G %d/%d B %d/%d)\n",
               fb_path, fb.id, fb.width, fb.height, fb.bpp, fb.stride, fb_format_name(fb.format), fb.r_off,
               fb.r_len, fb.g_off, fb.g_len, fb.b_off, fb.b_len);
    } else {
        printf("framebuffer: %s\n", err);
        rc = 1;
        fb.width = 1024;
        fb.height = 768;
    }
    touch_t t;
    if (touch_open(&t, touch_path, fb.width, fb.height, false, err, sizeof(err)) == 0) {
        printf("touchscreen: %s \"%s\", x %d..%d, y %d..%d\n", t.path, t.name, t.min_x, t.max_x, t.min_y,
               t.max_y);
        if (touch_load_cal(&t, app.cal_file) == 0)
            printf("calibration: %s: swap_xy=%d x=%.5f*raw%+.1f y=%.5f*raw%+.1f\n", app.cal_file, t.cal.swap_xy,
                   t.cal.ax, t.cal.bx, t.cal.ay, t.cal.by);
        else
            printf("calibration: the device's own ranges (no %s)\n", app.cal_file);
        touch_close(&t);
    } else {
        printf("touchscreen: %s\n", err);
    }
    keys_t k;
    if (keys_open(&k) == 0) {
        printf("buttons: \"%s\" (Home: once Start, twice Recent, held AURA, x3 out)\n", k.name);
        keys_close(&k);
    } else {
        printf("buttons: no Home key found\n");
    }
    sys_backlight_t b;
    if (sys_backlight_find(&b))
        printf("backlight: %s, %d of %d\n", b.name, sys_backlight_get(&b), b.max);
    else
        printf("backlight: none\n");
    if (!access("/dev/dri/card0", F_OK))
        printf("gpu: /dev/dri/card0 exists -- not used: this UI renders in software\n");
    return rc;
}

static void usage(void)
{
    fprintf(stderr, "usage: cascadia-ui [--probe | --restore-console] [--fb PATH] [--touch PATH] [--cal FILE]\n"
                    "                   [--no-grab] [--demo]\n");
}

int main(int argc, char **argv)
{
    char err[256];
    bool do_probe = false;
    app.cal_file = "/etc/cascadia-ui/touch.conf";
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--probe")) do_probe = true;
        else if (!strcmp(a, "--restore-console")) { vt_give_back(); return 0; }
        else if (!strcmp(a, "--fb") && i + 1 < argc) fb_path = argv[++i];
        else if (!strcmp(a, "--touch") && i + 1 < argc) touch_path = argv[++i];
        else if (!strcmp(a, "--cal") && i + 1 < argc) app.cal_file = argv[++i];
        else if (!strcmp(a, "--no-grab")) grab = false;
        else if (!strcmp(a, "--demo")) demo = true;
        else if (!strcmp(a, "--version")) { printf("cascadia-ui %s\n", CASCADIA_VERSION); return 0; }
        else { usage(); return 2; }
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (do_probe) return probe();

    app.start_us = app_now_us();
    if (fb_open(&app.fb, fb_path, err, sizeof(err)) != 0) {
        fprintf(stderr, "cascadia-ui: %s\n", err);
        return 1;
    }
    printf("cascadia-ui %s: %s %dx%d %s stride %d\n", CASCADIA_VERSION, fb_path, app.fb.width, app.fb.height,
           fb_format_name(app.fb.format), app.fb.stride);
    if (touch_open(&app.touch, touch_path, app.fb.width, app.fb.height, grab, err, sizeof(err)) == 0) {
        app.have_touch = true;
        bool cal = touch_load_cal(&app.touch, app.cal_file) == 0;
        printf("touch: %s \"%s\" x %d..%d y %d..%d, %s%s\n", app.touch.path, app.touch.name, app.touch.min_x,
               app.touch.max_x, app.touch.min_y, app.touch.max_y, cal ? "calibration " : "default calibration",
               cal ? app.cal_file : "");
        if (grab && !app.touch.grabbed) printf("touch: could not grab it -- another reader also sees touches\n");
    } else {
        fprintf(stderr, "cascadia-ui: %s -- running without touch\n", err);
    }
    app.have_keys = keys_open(&app.keys) == 0;
    printf("buttons: %s (and Home from p105-keys, on %s)\n", app.have_keys ? app.keys.name : "no evdev device",
           "/run/cascadia-ui.ctl");
    sys_backlight_find(&app.backlight);

    struct sigaction sa = {0};
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    sigaction(SIGUSR1, &sa, NULL);
    sigaction(SIGUSR2, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGCHLD, SIG_DFL);
    int crash[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
    for (unsigned i = 0; i < sizeof(crash) / sizeof(crash[0]); i++) signal(crash[i], on_crash);

    /* the boot splash, if it is up: it finishes (AURA's greeting too, if
     * that is on), leaves the screen black and ends; then Start fades in */
    bool from_splash = false;
    if (!access("/run/slate-splash", F_OK) && splash_running()) {
        FILE *f = fopen("/run/slate-splash.done", "w");
        if (f) fclose(f);
        for (int i = 0; i < 40 && splash_running(); i++) usleep(100000);
        from_splash = true;
        printf("splash: handed over\n");
    }
    if (vt_take() != 0) printf("console: no KDSETMODE -- the text console may draw over the UI\n");
    fb_clear(&app.fb);

    lv_init();
    lv_tick_set_cb(tick_ms);
    app.disp = lv_display_create(app.fb.width, app.fb.height);
    lv_color_format_t cf = app.fb.format == FB_FMT_RGB565 ? LV_COLOR_FORMAT_RGB565 : LV_COLOR_FORMAT_XRGB8888;
    lv_display_set_color_format(app.disp, cf);
    /* a band of the screen at a time: a sixth (512 KiB at 1024x768x4).  A
     * third, a twelfth or the whole screen measured the same when scrolling
     * (ui/scripts/bench.sh, 2026-12-01): the cost is the pixels, not the
     * passes.  CASCADIA_UI_BAND=N: 1/N of the screen instead. */
    const char *band = getenv("CASCADIA_UI_BAND");
    int nb = band ? atoi(band) : 6;
    if (nb < 1 || nb > 16) nb = 6;
    uint32_t rows = (app.fb.height + nb - 1) / nb;
    uint32_t bufsz = lv_draw_buf_width_to_stride(app.fb.width, cf) * rows;
    void *buf = malloc(bufsz);
    if (!buf) { vt_give_back(); fprintf(stderr, "cascadia-ui: no memory for the draw buffer\n"); return 1; }
    lv_display_set_buffers(app.disp, buf, NULL, bufsz, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(app.disp, flush_cb);
    metrics_attach(app.disp);

    app.indev = lv_indev_create();
    lv_indev_set_type(app.indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(app.indev, touch_read_cb);
    lv_indev_set_display(app.indev, app.disp);

    ui_create();
    if (from_splash) ui_fade_in();
    if (ctl_open() < 0) printf("ctl: no /run/cascadia-ui.ctl\n");
    printf("cascadia-ui: running (Home x3, the Exit button or SIGTERM to leave)\n");

    uint64_t last_metrics = app_now_us(), last_demo = app_now_us();
    while (!app.quit) {
        if (sig_quit) { app_quit(sig_quit == SIGTERM ? "SIGTERM" : sig_quit == SIGINT ? "SIGINT" : "SIGHUP"); break; }
        if (sig_next_tab) { sig_next_tab = 0; ui_demo_step(); }
        if (sig_demo) { sig_demo = 0; demo = !demo; printf("demo: %s\n", demo ? "on" : "off"); }

        uint32_t wait = lv_timer_handler();
        uint64_t now = app_now_us();
        if (now - last_metrics >= 1000000) { last_metrics = now; metrics_tick(); }
        if (demo && now - last_demo >= 2000000) { last_demo = now; ui_demo_step(); }
        if (wait == LV_NO_TIMER_READY || wait > 1000) wait = 1000;
        if (demo && wait > 50) wait = 50;

        struct pollfd p[12];
        int n = 0, tfd = -1, kfd = -1;
        if (app.have_touch) { tfd = n; p[n].fd = app.touch.fd; p[n++].events = POLLIN; }
        if (app.have_keys) { kfd = n; p[n].fd = app.keys.fd; p[n++].events = POLLIN; }
        int cfd = -1;
        if (ctl_fd() >= 0) { cfd = n; p[n].fd = ctl_fd(); p[n++].events = POLLIN; }
        int pf[8], np = proc_fds(pf, 8);
        for (int i = 0; i < np; i++) { p[n].fd = pf[i]; p[n++].events = POLLIN; }
        if (np == 0 && proc_running() && wait > 100) wait = 100;   /* reap */
        int kw = keys_timeout_ms(&app.keys, app_now_us());
        if (kw >= 0 && (uint32_t)kw < wait) wait = (uint32_t)kw;
        int r = poll(p, n, (int)wait);
        if (r < 0 && errno != EINTR) break;
        if (r > 0) {
            if (tfd >= 0 && (p[tfd].revents & POLLIN) && touch_poll(&app.touch) && !app.suspended) {
                metrics_touch_event(app.touch.last_event_us);
                lv_timer_resume(lv_indev_get_read_timer(app.indev));
                lv_indev_read(app.indev);
            }
            if (kfd >= 0 && (p[kfd].revents & POLLIN)) keys_read(&app.keys, app_now_us());
            if (cfd >= 0 && (p[cfd].revents & POLLIN)) ctl_poll();
        }
        home_action_t h = keys_tick(&app.keys, app_now_us());
        if (h != HOME_NONE) ui_home_button(h);
        proc_poll();
    }

    printf("cascadia-ui: leaving (%s)\n", quit_reason[0] ? quit_reason : "?");
    ctl_close();
    /* the iPad going down: the shutdown screen (slate-splash) has the glass */
    bool down = !access("/run/slate-shutdown", F_OK);
    if (!down) {
        fb_clear(&app.fb);
        vt_give_back();
    }
    touch_close(&app.touch);
    keys_close(&app.keys);
    fb_close(&app.fb);
    return 0;
}

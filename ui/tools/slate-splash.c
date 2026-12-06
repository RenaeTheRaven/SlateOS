/*
 * slate-splash -- Slate OS's boot splash and shutdown screen, straight on
 * the framebuffer (no LVGL, no libraries: it starts first thing in stage 2).
 *
 *   slate-splash                  the boot splash, until Slate OS takes over
 *   slate-splash --check-diag     exit 0 if Volume Up is held (diagnostic boot)
 *   slate-splash --shutdown poweroff|reboot
 *
 * Boot: black, the Slate OS mark fading in, and a bar with what is
 * starting.  The progress is genuine: stage 2 writes "PERCENT ID" to
 * /run/slate-splash at each step it reaches (ids: scripts/make-assets.py
 * SPLASH_TEXT), and the bar follows it.  When Slate OS's UI is about to
 * draw it creates /run/slate-splash.done: the splash fades out -- through
 * AURA's greeting first, if Settings > AURA turned it on
 * (/etc/cascadia-ui/greeting) -- leaves the screen black and ends, and
 * the UI fades Start in.  Without a UI (no touchscreen, CASCADIA_UI off)
 * it ends on SIGTERM or after 2 minutes, and gives the console back.
 *
 * The Android edition's variant (-DSLATE_SPLASH_PLAIN, android/splash): the
 * wordmark alone on black, the bar and the step, nothing else.  It is
 * started by stage 1, the first thing after /dev is there, and draws its
 * first frame at once and in full, before any timer is needed.  The
 * launcher (android/target/slate-android) writes the steps it reaches and
 * ends it with "hold" in /run/slate-splash.done: the picture is left as it
 * is, for Android's composer to draw over, and nothing is cleared.
 *
 * Shutdown: stage 2's way down starts it before it stops everything; it
 * ignores SIGTERM, keeps the screen its own (the UI gives the console back
 * as it ends), and is ended by the SIGKILL that comes after.
 */
#include "splash_assets.h"

#include <fcntl.h>
#include <stdbool.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <math.h>
#include <dirent.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define STATE "/run/slate-splash"
#define DONE "/run/slate-splash.done"
#define GREETING "/etc/cascadia-ui/greeting"

static uint8_t *fb;
static int W, H, stride, tty = -1;
static volatile sig_atomic_t stop;

static void on_term(int s) { (void)s; stop = 1; }

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static void px(int x, int y, unsigned r, unsigned g, unsigned b)
{
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    uint8_t *p = fb + (size_t)y * stride + (size_t)x * 4;
    p[0] = (uint8_t)b; p[1] = (uint8_t)g; p[2] = (uint8_t)r; p[3] = 0;
}

static void clear_rect(int x0, int y0, int w, int h)
{
    for (int y = y0; y < y0 + h; y++)
        if (y >= 0 && y < H) memset(fb + (size_t)y * stride + (size_t)(x0 < 0 ? 0 : x0) * 4, 0, (size_t)(w - (x0 < 0 ? -x0 : 0)) * 4);
}

/* an image at (x, y), over black, at opacity k (0..1): RGBA, or an A8 mask in colour */
static void draw(const sp_img_t *im, int x, int y, double k, bool rgba, uint32_t color)
{
    unsigned cr = color >> 16 & 255, cg = color >> 8 & 255, cb = color & 255, kk = (unsigned)(k * 256);
    for (int j = 0; j < im->h; j++)
        for (int i = 0; i < im->w; i++) {
            if (rgba) {
                const uint8_t *s = im->px + ((size_t)j * im->w + i) * 4;
                unsigned a = s[3] * kk >> 8;
                px(x + i, y + j, s[0] * a / 255, s[1] * a / 255, s[2] * a / 255);
            } else {
                unsigned a = im->px[(size_t)j * im->w + i] * kk >> 8;
                px(x + i, y + j, cr * a / 255, cg * a / 255, cb * a / 255);
            }
        }
}

static const sp_img_t *text(const char *id)
{
    for (unsigned i = 0; i < sizeof(sp_text) / sizeof(sp_text[0]); i++)
        if (!strcmp(sp_text[i].id, id)) return &sp_text[i];
    return NULL;
}

/* the bar: w x 4, filled to f (0..1), at opacity k */
static void bar(int x, int y, int w, double f, double k)
{
    int fill = (int)(w * f);
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < w; i++) {
            if (i < fill) px(x + i, y + j, (unsigned)(124 * k), (unsigned)(77 * k), (unsigned)(255 * k));   /* Slate violet */
            else px(x + i, y + j, (unsigned)(29 * k), (unsigned)(24 * k), (unsigned)(51 * k));
        }
}

#ifndef SLATE_SPLASH_PLAIN
/* AURA's ring, anti-aliased, at opacity k */
static void ring(int cx, int cy, double r, double t, double k)
{
    for (int y = (int)(cy - r - t - 2); y <= cy + r + t + 2; y++)
        for (int x = (int)(cx - r - t - 2); x <= cx + r + t + 2; x++) {
            double d = fabs(hypot(x - cx, y - cy) - r);
            double a = d < t / 2 ? 1 : d < t / 2 + 1 ? t / 2 + 1 - d : 0;
            if (a <= 0) continue;
            /* violet, lighter at the top */
            double g = (double)(y - (cy - r)) / (2 * r);
            px(x, y, (unsigned)((180 - 60 * g) * a * k), (unsigned)((140 - 80 * g) * a * k), (unsigned)(255 * a * k));
        }
}
#endif

static int open_fb(void)
{
    int fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (fd < 0) return -1;
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    if (ioctl(fd, FBIOGET_VSCREENINFO, &v) || ioctl(fd, FBIOGET_FSCREENINFO, &f) || v.bits_per_pixel != 32) { close(fd); return -1; }
    W = (int)v.xres; H = (int)v.yres; stride = (int)f.line_length;
    fb = mmap(NULL, (size_t)stride * H, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    return fb == MAP_FAILED ? -1 : 0;
}

static void graphics(bool on)
{
    if (tty < 0) tty = open("/dev/tty0", O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (tty >= 0) ioctl(tty, KDSETMODE, on ? KD_GRAPHICS : KD_TEXT);
}

static bool volume_up_held(void)
{
    DIR *d = opendir("/dev/input");
    struct dirent *e;
    bool held = false;
    while (d && !held && (e = readdir(d))) {
        if (strncmp(e->d_name, "event", 5)) continue;
        char p[300];
        snprintf(p, sizeof(p), "/dev/input/%s", e->d_name);
        int fd = open(p, O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        unsigned long bits[KEY_CNT / (8 * sizeof(long)) + 1] = {0}, st[KEY_CNT / (8 * sizeof(long)) + 1] = {0};
        const unsigned L = 8 * sizeof(long);
        if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) >= 0 && (bits[KEY_VOLUMEUP / L] >> (KEY_VOLUMEUP % L) & 1) &&
            ioctl(fd, EVIOCGKEY(sizeof(st)), st) >= 0)
            held = st[KEY_VOLUMEUP / L] >> (KEY_VOLUMEUP % L) & 1;
        close(fd);
    }
    if (d) closedir(d);
    return held;
}

/* the layout */
#ifdef SLATE_SPLASH_PLAIN
static int mark_x, mark_y, bar_x, bar_y, bar_w = 320, text_y;

static void layout(void)
{
    mark_x = (W - sp_wordmark.w) / 2;
    mark_y = H / 2 - sp_wordmark.h - 30;
    bar_x = (W - bar_w) / 2;
    bar_y = H / 2 + 40;
    text_y = bar_y + 24;
}

static void draw_mark(double k)
{
    draw(&sp_wordmark, mark_x, mark_y, k, false, 0xffffff);
}

/* one line in the kernel's log, with its clock: what the timings are read from */
static void kmsg(const char *m)
{
    int fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
    if (fd >= 0) { if (write(fd, m, strlen(m)) < 0) { /* nothing to do about it */ } close(fd); }
}
#else
#define LOGO_Y 250
static int logo_x, mark_x, mark_y, bar_x, bar_y = 560, bar_w = 280, text_y = 584;

static void layout(void)
{
    logo_x = (W - sp_logo.w) / 2;
    mark_x = (W - sp_wordmark.w) / 2;
    mark_y = LOGO_Y + sp_logo.h + 26;
    bar_x = (W - bar_w) / 2;
}

static void draw_mark(double k)
{
    draw(&sp_logo, logo_x, LOGO_Y, k, true, 0);
    draw(&sp_wordmark, mark_x, mark_y, k, false, 0xf4f1ff);
}
#endif

static void draw_status(const sp_img_t *t, double k)
{
    clear_rect(0, text_y, W, 32);
    if (t) draw(t, (W - t->w) / 2, text_y, k, false, 0xa7a2c6);
}

static double ease(double t) { return t <= 0 ? 0 : t >= 1 ? 1 : t * t * (3 - 2 * t); }

static int shutdown_screen(const char *what)
{
    signal(SIGTERM, SIG_IGN);
    signal(SIGHUP, SIG_IGN);
    signal(SIGINT, SIG_IGN);
    const sp_img_t *t = text(!strcmp(what, "reboot") ? "reboot" : "poweroff");
    double t0 = now();
    memset(fb, 0, (size_t)stride * H);
    for (;;) {
        /* the UI may give the console back as it ends, and the console then
         * draws: the screen is taken back and drawn again, until SIGKILL */
        int mode = KD_GRAPHICS;
        if (tty < 0 || ioctl(tty, KDGETMODE, &mode) || mode != KD_GRAPHICS) {
            graphics(true);
            memset(fb, 0, (size_t)stride * H);      /* whatever the console drew */
        }
        double k = ease((now() - t0) / 0.5);
        draw_mark(k);
        draw_status(t, k);
        usleep(k < 1 ? 30000 : 150000);
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--check-diag")) return volume_up_held() ? 0 : 1;
    /* the console's text back on the screen (after a splash that was held) */
    if (argc > 1 && !strcmp(argv[1], "--console")) { graphics(false); return tty >= 0 ? 0 : 1; }
    if (open_fb() != 0) { fprintf(stderr, "slate-splash: no 32 bpp /dev/fb0\n"); return 1; }
    layout();
    if (argc > 2 && !strcmp(argv[1], "--shutdown")) return shutdown_screen(argv[2]);

    signal(SIGTERM, on_term);
    signal(SIGINT, on_term);
    signal(SIGHUP, on_term);
    unlink(DONE);
    graphics(true);
    memset(fb, 0, (size_t)stride * H);

    double t0 = now(), shown = 0, target = 0, last_read = 0;
    char id[32] = "start";
    const sp_img_t *st = text(id);
    bool handoff = false;
#ifdef SLATE_SPLASH_PLAIN
    /* everything at once, in full: this runs before the boot has a timer to
     * fade with, and the first frame is what tells a start from a hang */
    draw_mark(1);
    bar(bar_x, bar_y, bar_w, 0, 1);
    draw_status(st, 1);
    kmsg("slate-splash: first frame\n");
    bool hold = false;
    while (!stop && now() - t0 < 300) {
        if (now() - last_read > 0.05) {
            last_read = now();
            FILE *f = fopen(STATE, "r");
            int p;
            char nid[32];
            if (f) {
                if (fscanf(f, "%d %31s", &p, nid) == 2) {
                    target = p < 0 ? 0 : p > 100 ? 1 : p / 100.0;
                    if (strcmp(nid, id)) { snprintf(id, sizeof(id), "%s", nid); st = text(id); draw_status(st, 1); }
                }
                fclose(f);
            }
            f = fopen(DONE, "r");
            if (f) {
                char how[8] = "";
                if (fscanf(f, "%7s", how) == 1 && !strcmp(how, "hold")) hold = true;
                fclose(f);
                handoff = true;
                break;
            }
        }
        /* the bar is where the boot is: it moves to a step when the step is
         * reached, and nothing is drawn while nothing changes */
        if (fabs(target - shown) > 0.002) {
            shown += (target - shown) * 0.25;
            bar(bar_x, bar_y, bar_w, shown, 1);
        }
        usleep(33000);
    }
    if (handoff && hold) {
        /* Android's composer draws next: the picture stays until it does */
        bar(bar_x, bar_y, bar_w, target, 1);
        kmsg("slate-splash: held for Android\n");
        return 0;
    }
    memset(fb, 0, (size_t)stride * H);
    graphics(false);
    return 0;
#else
    while (!stop && now() - t0 < 120) {
        double t = now() - t0;
        /* the mark fades in over 0.8 s */
        if (t < 0.9) draw_mark(ease(t / 0.8));
        if (now() - last_read > 0.05) {
            last_read = now();
            FILE *f = fopen(STATE, "r");
            int p;
            char nid[32];
            if (f) {
                if (fscanf(f, "%d %31s", &p, nid) == 2) {
                    target = p < 0 ? 0 : p > 100 ? 1 : p / 100.0;
                    if (strcmp(nid, id)) { snprintf(id, sizeof(id), "%s", nid); st = text(id); draw_status(st, 1); }
                }
                fclose(f);
            }
            if (!access(DONE, F_OK)) { handoff = true; break; }
        }
        double k = ease(t / 0.8);
        shown += (target - shown) * 0.12;
        bar(bar_x, bar_y, bar_w, shown, k);
        if (t < 0.9) draw_status(st, k);
        usleep(33000);
    }
    if (!handoff) {
        /* no UI took over: the console back */
        memset(fb, 0, (size_t)stride * H);
        graphics(false);
        return 0;
    }

    /* the bar fills, then everything fades */
    for (int i = 0; i < 8; i++) { shown += (1 - shown) * 0.4; bar(bar_x, bar_y, bar_w, shown, 1); usleep(25000); }
    st = text("ready");
    draw_status(st, 1);
    usleep(150000);
    double f0 = now();
    while (now() - f0 < 0.35) {
        double k = 1 - ease((now() - f0) / 0.35);
        draw_mark(k);
        bar(bar_x, bar_y, bar_w, 1, k);
        draw_status(st, k);
        usleep(20000);
    }
    memset(fb, 0, (size_t)stride * H);

    if (!access(GREETING, F_OK)) {
        /* AURA's greeting: the ring and the time of day's words */
        time_t tt = time(NULL);
        struct tm tm;
        localtime_r(&tt, &tm);
        int g = tm.tm_year < 120 ? 3 : tm.tm_hour < 12 ? 0 : tm.tm_hour < 18 ? 1 : 2;
        const sp_img_t *gt = &sp_greet[g];
        int cy = H / 2 - 50;
        double g0 = now();
        while (now() - g0 < 1.9) {
            double e = now() - g0, k = e < 0.4 ? ease(e / 0.4) : e > 1.5 ? 1 - ease((e - 1.5) / 0.4) : 1;
            /* the ring breathes */
            double r = 44 + 3 * sin(e * 5);
            clear_rect(W / 2 - 60, cy - 60, 120, 120);
            ring(W / 2, cy, r, 4, k);
            draw(&sp_aura, (W - sp_aura.w) / 2, cy - sp_aura.h / 2, k, false, 0xd9ccff);
            draw(gt, (W - gt->w) / 2, cy + 80, k, false, 0xf4f1ff);
            usleep(25000);
        }
        memset(fb, 0, (size_t)stride * H);
    }
    /* the screen is black and still KD_GRAPHICS: the UI draws next */
    return 0;
#endif
}

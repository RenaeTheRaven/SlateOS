/*
 * The touchscreen, through evdev.  One finger: the single-touch axes (ABS_X,
 * ABS_Y, BTN_TOUCH) where the driver has them, else slot 0 of the multi-touch
 * protocol.  Coordinates go through a calibration -- the device's own ranges
 * scaled to the screen by default, or a file written by the calibration
 * screen -- and are clamped to the screen.
 *
 * The device is grabbed (EVIOCGRAB) while the UI runs, so nothing else that
 * reads it (fbkeyboard, if it were still running) acts on the same touches.
 * The grab ends with the file descriptor, so a crash cannot leave it held.
 */
#include "hal/touch.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define BITS_PER_LONG (sizeof(long) * 8)
#define NLONGS(n) (((n) + BITS_PER_LONG - 1) / BITS_PER_LONG)
static int test_bit(const unsigned long *b, int n) { return (b[n / BITS_PER_LONG] >> (n % BITS_PER_LONG)) & 1; }

static uint64_t now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + ts.tv_nsec / 1000;
}

static bool is_touchscreen(int fd, bool *single)
{
    unsigned long ev[NLONGS(EV_CNT)] = {0}, abs[NLONGS(ABS_CNT)] = {0}, key[NLONGS(KEY_CNT)] = {0};
    if (ioctl(fd, EVIOCGBIT(0, sizeof(ev)), ev) < 0) return false;
    if (!test_bit(ev, EV_ABS)) return false;
    ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs)), abs);
    ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key)), key);
    bool st = test_bit(abs, ABS_X) && test_bit(abs, ABS_Y);
    bool mt = test_bit(abs, ABS_MT_POSITION_X) && test_bit(abs, ABS_MT_POSITION_Y);
    if (!st && !mt) return false;
    if (!test_bit(key, BTN_TOUCH) && !mt) return false;
    *single = st;
    return true;
}

static int open_dev(touch_t *t, const char *path, bool *single)
{
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return -1;
    if (!is_touchscreen(fd, single)) { close(fd); return -1; }
    snprintf(t->path, sizeof(t->path), "%s", path);
    return fd;
}

void touch_default_cal(touch_t *t, touch_cal_t *cal)
{
    cal->swap_xy = false;
    double rx = t->max_x - t->min_x, ry = t->max_y - t->min_y;
    cal->ax = rx > 0 ? (t->scr_w - 1) / rx : 1;
    cal->bx = -t->min_x * cal->ax;
    cal->ay = ry > 0 ? (t->scr_h - 1) / ry : 1;
    cal->by = -t->min_y * cal->ay;
}

void touch_map(const touch_t *t, const touch_cal_t *cal, int rx, int ry, int *sx, int *sy)
{
    if (cal->swap_xy) { int tmp = rx; rx = ry; ry = tmp; }
    double x = cal->ax * rx + cal->bx, y = cal->ay * ry + cal->by;
    int ix = (int)(x + 0.5), iy = (int)(y + 0.5);
    if (ix < 0) ix = 0;
    if (iy < 0) iy = 0;
    if (ix >= t->scr_w) ix = t->scr_w - 1;
    if (iy >= t->scr_h) iy = t->scr_h - 1;
    *sx = ix;
    *sy = iy;
}

void touch_set_cal(touch_t *t, const touch_cal_t *cal)
{
    t->cal = *cal;
    touch_map(t, &t->cal, t->raw_x, t->raw_y, &t->x, &t->y);
}

int touch_open(touch_t *t, const char *path, int scr_w, int scr_h, bool grab, char *err, size_t errlen)
{
    bool single = false;
    memset(t, 0, sizeof(*t));
    t->fd = -1;
    t->scr_w = scr_w;
    t->scr_h = scr_h;
    t->p_down = -1;
    if (path) {
        t->fd = open_dev(t, path, &single);
        if (t->fd < 0) {
            snprintf(err, errlen, "%s: not a touchscreen, or cannot open it (%s)", path, strerror(errno));
            return -1;
        }
    } else {
        DIR *d = opendir("/dev/input");
        struct dirent *e;
        char names[64][32];
        int n = 0;
        while (d && (e = readdir(d)) && n < 64)
            if (!strncmp(e->d_name, "event", 5))
                snprintf(names[n++], sizeof(names[0]), "%s", e->d_name);
        if (d) closedir(d);
        /* in number order: event0 before event10 */
        for (int i = 0; i < n; i++)
            for (int j = i + 1; j < n; j++)
                if (atoi(names[j] + 5) < atoi(names[i] + 5)) {
                    char tmp[32];
                    memcpy(tmp, names[i], 32); memcpy(names[i], names[j], 32); memcpy(names[j], tmp, 32);
                }
        for (int i = 0; i < n && t->fd < 0; i++) {
            char p[64];
            snprintf(p, sizeof(p), "/dev/input/%s", names[i]);
            t->fd = open_dev(t, p, &single);
        }
        if (t->fd < 0) {
            snprintf(err, errlen, "no touchscreen in /dev/input (absolute X/Y and BTN_TOUCH)");
            return -1;
        }
    }
    ioctl(t->fd, EVIOCGNAME(sizeof(t->name) - 1), t->name);
    int clk = CLOCK_MONOTONIC;
    ioctl(t->fd, EVIOCSCLOCKID, &clk);

    struct input_absinfo ax, ay;
    int cx = single ? ABS_X : ABS_MT_POSITION_X, cy = single ? ABS_Y : ABS_MT_POSITION_Y;
    if (ioctl(t->fd, EVIOCGABS(cx), &ax) < 0 || ioctl(t->fd, EVIOCGABS(cy), &ay) < 0 ||
        ax.maximum <= ax.minimum || ay.maximum <= ay.minimum) {
        snprintf(err, errlen, "%s: no usable axis ranges", t->path);
        close(t->fd);
        t->fd = -1;
        return -1;
    }
    t->min_x = ax.minimum; t->max_x = ax.maximum;
    t->min_y = ay.minimum; t->max_y = ay.maximum;
    t->raw_x = t->p_raw_x = (ax.minimum + ax.maximum) / 2;
    t->raw_y = t->p_raw_y = (ay.minimum + ay.maximum) / 2;
    touch_default_cal(t, &t->cal);
    touch_map(t, &t->cal, t->raw_x, t->raw_y, &t->x, &t->y);
    if (grab)
        t->grabbed = ioctl(t->fd, EVIOCGRAB, (void *)1) == 0;
    return 0;
}

void touch_grab(touch_t *t, bool on)
{
    if (t->fd < 0) return;
    if (on && !t->grabbed) t->grabbed = ioctl(t->fd, EVIOCGRAB, (void *)1) == 0;
    else if (!on && t->grabbed) { ioctl(t->fd, EVIOCGRAB, (void *)0); t->grabbed = false; }
}

void touch_close(touch_t *t)
{
    if (t->fd >= 0) {
        if (t->grabbed) ioctl(t->fd, EVIOCGRAB, (void *)0);
        close(t->fd);
    }
    t->fd = -1;
}

bool touch_poll(touch_t *t)
{
    struct input_event ev[64];
    bool changed = false;
    for (;;) {
        ssize_t r = read(t->fd, ev, sizeof(ev));
        if (r <= 0) break;
        for (size_t i = 0; i < (size_t)r / sizeof(ev[0]); i++) {
            struct input_event *e = &ev[i];
            if (e->type == EV_ABS) {
                switch (e->code) {
                case ABS_X: t->p_raw_x = e->value; t->p_dirty = true; break;
                case ABS_Y: t->p_raw_y = e->value; t->p_dirty = true; break;
                case ABS_MT_SLOT: t->p_slot = e->value; break;
                case ABS_MT_POSITION_X: if (t->p_slot == 0) { t->p_raw_x = e->value; t->p_dirty = true; } break;
                case ABS_MT_POSITION_Y: if (t->p_slot == 0) { t->p_raw_y = e->value; t->p_dirty = true; } break;
                case ABS_MT_TRACKING_ID: if (t->p_slot == 0) { t->p_down = e->value >= 0; t->p_dirty = true; } break;
                }
            } else if (e->type == EV_KEY && e->code == BTN_TOUCH) {
                t->p_down = e->value != 0;
                t->p_dirty = true;
            } else if (e->type == EV_SYN && e->code == SYN_DROPPED) {
                /* the queue overflowed: forget the partial report, lift the finger */
                t->p_dirty = false;
                t->p_down = -1;
                if (t->down) { t->down = false; changed = true; }
            } else if (e->type == EV_SYN && e->code == SYN_REPORT && t->p_dirty) {
                t->raw_x = t->p_raw_x;
                t->raw_y = t->p_raw_y;
                if (t->p_down >= 0) t->down = t->p_down;
                t->p_down = -1;
                t->p_dirty = false;
                touch_map(t, &t->cal, t->raw_x, t->raw_y, &t->x, &t->y);
                t->last_event_us = (uint64_t)e->input_event_sec * 1000000u + e->input_event_usec;
                t->events++;
                changed = true;
            }
        }
    }
    (void)now_us;
    return changed;
}

int touch_load_cal(touch_t *t, const char *file)
{
    FILE *f = fopen(file, "r");
    if (!f) return -1;
    touch_cal_t c;
    int swap = 0;
    char dev[128] = "";
    char line[256];
    int got = 0;
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "swap_xy=%d", &swap) == 1) got |= 1;
        else if (sscanf(line, "x=%lf %lf", &c.ax, &c.bx) == 2) got |= 2;
        else if (sscanf(line, "y=%lf %lf", &c.ay, &c.by) == 2) got |= 4;
        else sscanf(line, "device=%127[^\n]", dev);
    }
    fclose(f);
    if (got != 7) return -1;
    /* a calibration made for another device is not this one's */
    if (dev[0] && strcmp(dev, t->name)) return -1;
    c.swap_xy = swap != 0;
    touch_set_cal(t, &c);
    t->cal_from_file = true;
    return 0;
}

int touch_save_cal(const touch_t *t, const touch_cal_t *cal, const char *file)
{
    char dir[512], tmp[520];
    snprintf(dir, sizeof(dir), "%s", file);
    char *slash = strrchr(dir, '/');
    if (slash && slash != dir) {
        *slash = 0;
        for (char *p = dir + 1; *p; p++)
            if (*p == '/') { *p = 0; mkdir(dir, 0755); *p = '/'; }
        mkdir(dir, 0755);
    }
    snprintf(tmp, sizeof(tmp), "%s.tmp", file);
    FILE *f = fopen(tmp, "w");
    if (!f) return -1;
    fprintf(f, "# Cascadia UI touch calibration: screen = a * raw + b, after swap_xy\n");
    fprintf(f, "device=%s\nswap_xy=%d\nx=%.9f %.4f\ny=%.9f %.4f\n", t->name, cal->swap_xy, cal->ax,
            cal->bx, cal->ay, cal->by);
    if (fclose(f) != 0) return -1;
    return rename(tmp, file);
}

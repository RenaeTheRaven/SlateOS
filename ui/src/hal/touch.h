/* A touchscreen through evdev, with calibration. */
#ifndef CASCADIA_HAL_TOUCH_H
#define CASCADIA_HAL_TOUCH_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

typedef struct {
    bool swap_xy;           /* raw x/y exchanged before scaling */
    double ax, bx;          /* screen x = ax * raw + bx */
    double ay, by;          /* screen y = ay * raw + by */
} touch_cal_t;

typedef struct {
    int fd;
    char path[64];
    char name[128];
    bool grabbed;
    int min_x, max_x, min_y, max_y;     /* the device's own ranges */
    int scr_w, scr_h;
    touch_cal_t cal;
    bool cal_from_file;
    /* state, committed at each SYN_REPORT */
    bool down;
    int raw_x, raw_y;
    int x, y;               /* on screen, clamped */
    uint64_t last_event_us; /* CLOCK_MONOTONIC of the last committed report */
    /* pending, before SYN_REPORT */
    int p_raw_x, p_raw_y, p_slot;
    int p_down;             /* -1 unchanged, 0 up, 1 down */
    bool p_dirty;
    unsigned long events;   /* reports committed, for the metrics */
} touch_t;

/* path NULL: the first device with absolute X/Y and BTN_TOUCH. */
int touch_open(touch_t *t, const char *path, int scr_w, int scr_h, bool grab, char *err, size_t errlen);
void touch_close(touch_t *t);
/* take the device for ourselves (EVIOCGRAB), or let it go */
void touch_grab(touch_t *t, bool on);
/* Reads what is there without blocking; true if the state changed. */
bool touch_poll(touch_t *t);
void touch_default_cal(touch_t *t, touch_cal_t *cal);
void touch_set_cal(touch_t *t, const touch_cal_t *cal);
int touch_load_cal(touch_t *t, const char *file);
int touch_save_cal(const touch_t *t, const touch_cal_t *cal, const char *file);
/* screen position of a raw point under cal */
void touch_map(const touch_t *t, const touch_cal_t *cal, int rx, int ry, int *sx, int *sy);

#endif

/* The one application state the HAL, the metrics and the screens share. */
#ifndef CASCADIA_APP_H
#define CASCADIA_APP_H

#include <stdbool.h>
#include <stdint.h>

#include "hal/fb.h"
#include "hal/keys.h"
#include "hal/touch.h"
#include "sys/sysinfo.h"
#include "lvgl.h"

typedef struct {
    /* frames that drew something, over the last window */
    double fps;
    double frame_ms_avg, frame_ms_max;
    double latency_ms_avg, latency_ms_max;  /* touch report -> pixels on screen */
    int latency_samples;
    /* totals */
    unsigned long frames;
    unsigned long long px_flushed;
    unsigned long long flush_us;        /* in fb_blit, all told */
} metrics_t;

typedef struct {
    fb_t fb;
    touch_t touch;
    bool have_touch;
    keys_t keys;
    bool have_keys;
    sys_backlight_t backlight;
    lv_display_t *disp;
    lv_indev_t *indev;
    const char *cal_file;
    bool reduce_motion;
    bool suspended;             /* an installed app has the screen (apps.c) */
    volatile int quit;          /* set by app_quit(), signals, Home x3 */
    metrics_t m;
    sys_self_t self;            /* refreshed with the metrics */
    uint64_t start_us;
} app_t;

extern app_t app;

void app_quit(const char *why);
/* an installed fullscreen app takes the screen and the touchscreen, and
 * gives them back */
void app_suspend(void);
void app_resume(void);
uint64_t app_now_us(void);
/* ms for an animation, 0 under reduce_motion */
uint32_t app_anim_ms(uint32_t ms);

/* metrics.c */
void metrics_attach(lv_display_t *disp);
void metrics_touch_event(uint64_t event_us);
void metrics_tick(void);        /* once a second: window, log line */

#endif

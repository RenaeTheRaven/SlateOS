/*
 * What the UI costs, measured where it happens: a frame is a refresh that
 * flushed pixels, timed from LVGL's REFR_START to REFR_READY (render and
 * copy to the framebuffer); latency is from the touch report's kernel
 * timestamp to the end of the first frame drawn after it.  One line to
 * stdout every 5 s, so the log is the record of a run.
 */
#include "app.h"

#include <stdio.h>

static uint64_t refr_start_us;
static unsigned long win_frames;
static double win_ms_sum, win_ms_max;
static double win_lat_sum, win_lat_max;
static int win_lat_n;
static uint64_t pending_touch_us;
static uint64_t win_start_us;
static unsigned long flushes_at_start;
static unsigned long flush_count;
static int log_every = 5, log_count;
/* the same, over the log's 5 s */
static unsigned long lg_frames;
static double lg_ms_sum, lg_ms_max, lg_lat_sum, lg_lat_max;
static int lg_lat_n, lg_cpu_sum, lg_cpu_n;
static uint64_t lg_start_us;

/* main.c's flush callback counts here */
void metrics_flushed(unsigned long px);
void metrics_flushed(unsigned long px)
{
    flush_count++;
    app.m.px_flushed += px;
}

static void on_refr(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    uint64_t now = app_now_us();
    if (c == LV_EVENT_REFR_START) {
        refr_start_us = now;
        flushes_at_start = flush_count;
        return;
    }
    if (flush_count == flushes_at_start) return;  /* nothing was drawn */
    double ms = (now - refr_start_us) / 1000.0;
    win_frames++;
    app.m.frames++;
    win_ms_sum += ms;
    if (ms > win_ms_max) win_ms_max = ms;
    lg_frames++;
    lg_ms_sum += ms;
    if (ms > lg_ms_max) lg_ms_max = ms;
    if (pending_touch_us && now > pending_touch_us) {
        double lat = (now - pending_touch_us) / 1000.0;
        if (lat < 2000) {
            win_lat_sum += lat;
            if (lat > win_lat_max) win_lat_max = lat;
            win_lat_n++;
            lg_lat_sum += lat;
            if (lat > lg_lat_max) lg_lat_max = lat;
            lg_lat_n++;
        }
        pending_touch_us = 0;
    }
}

void metrics_attach(lv_display_t *disp)
{
    lv_display_add_event_cb(disp, on_refr, LV_EVENT_REFR_START, NULL);
    lv_display_add_event_cb(disp, on_refr, LV_EVENT_REFR_READY, NULL);
    win_start_us = lg_start_us = app_now_us();
}

void metrics_touch_event(uint64_t event_us)
{
    /* the oldest report not yet on screen: the latency a finger feels */
    if (!pending_touch_us) pending_touch_us = event_us ? event_us : app_now_us();
}

void metrics_tick(void)
{
    uint64_t now = app_now_us();
    double secs = (now - win_start_us) / 1e6;
    if (secs <= 0) return;
    app.m.fps = win_frames / secs;
    app.m.frame_ms_avg = win_frames ? win_ms_sum / win_frames : 0;
    app.m.frame_ms_max = win_ms_max;
    app.m.latency_samples = win_lat_n;
    app.m.latency_ms_avg = win_lat_n ? win_lat_sum / win_lat_n : 0;
    app.m.latency_ms_max = win_lat_max;
    sys_self(&app.self);
    lg_cpu_sum += app.self.cpu_pct;
    lg_cpu_n++;
    if (++log_count >= log_every) {
        log_count = 0;
        double ls = (now - lg_start_us) / 1e6;
        sys_mem_t mem;
        sys_mem(&mem);
        static unsigned long long last_flush_us;
        double flush_ms = lg_frames ? (app.m.flush_us - last_flush_us) / 1000.0 / lg_frames : 0;
        last_flush_us = app.m.flush_us;
        printf("metrics: fps=%.1f frame_ms=%.1f/%.1f(avg/max) flush_ms=%.1f touch_latency_ms=%.1f/%.1f(n=%d) "
               "rss_kb=%ld hwm_kb=%ld cpu=%d%% mem_avail_kb=%ld frames=%lu\n",
               ls > 0 ? lg_frames / ls : 0, lg_frames ? lg_ms_sum / lg_frames : 0, lg_ms_max, flush_ms,
               lg_lat_n ? lg_lat_sum / lg_lat_n : 0, lg_lat_max, lg_lat_n, app.self.rss_kb,
               app.self.hwm_kb, lg_cpu_n ? lg_cpu_sum / lg_cpu_n : 0, mem.avail_kb, app.m.frames);
        fflush(stdout);
        lg_start_us = now;
        lg_frames = 0;
        lg_ms_sum = lg_ms_max = lg_lat_sum = lg_lat_max = 0;
        lg_lat_n = lg_cpu_sum = lg_cpu_n = 0;
    }
    win_start_us = now;
    win_frames = 0;
    win_ms_sum = win_ms_max = 0;
    win_lat_sum = win_lat_max = 0;
    win_lat_n = 0;
}

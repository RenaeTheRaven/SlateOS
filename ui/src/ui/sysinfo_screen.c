/* Everything the system says about itself, refreshed while it shows.  Each
 * section is two labels side by side, keys and values, one line each. */
#include "app.h"
#include "ui/stats.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

typedef struct { lv_obj_t *k, *v; char kb[512], vb[1024]; int kn, vn; } sec_t;

static lv_obj_t *scr, *perf_cpu, *perf_chart, *perf_mem_bar, *perf_mem;
static lv_chart_series_t *perf_ser[2];
static lv_timer_t *timer;
static sec_t s_dev, s_cpu, s_mem, s_bat, s_net, s_disp, s_ui;

static lv_obj_t *origin;

static void back(lv_event_t *e)
{
    lv_timer_pause(timer);
    screen_back(origin);
}

static void section(lv_obj_t *c, const char *head, sec_t *s)
{
    lv_obj_t *k = card(c, head);
    lv_obj_t *r = box(k);
    lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(r, 24, 0);
    s->k = label(r, F_BODY, C_MUTED, "");
    lv_obj_set_width(s->k, 170);
    s->v = label(r, F_BODY, C_TEXT, "");
    lv_obj_set_flex_grow(s->v, 1);
    lv_label_set_long_mode(s->v, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_line_space(s->k, 6, 0);
    lv_obj_set_style_text_line_space(s->v, 6, 0);
}

static void kv_begin(sec_t *s) { s->kn = s->vn = 0; s->kb[0] = s->vb[0] = 0; }

static void kv(sec_t *s, const char *key, const char *fmt, ...)
{
    if (s->kn) { s->kn += snprintf(s->kb + s->kn, sizeof(s->kb) - s->kn, "\n"); s->vn += snprintf(s->vb + s->vn, sizeof(s->vb) - s->vn, "\n"); }
    if (s->kn < (int)sizeof(s->kb)) s->kn += snprintf(s->kb + s->kn, sizeof(s->kb) - s->kn, "%s", key);
    va_list ap;
    va_start(ap, fmt);
    if (s->vn < (int)sizeof(s->vb)) s->vn += vsnprintf(s->vb + s->vn, sizeof(s->vb) - s->vn, fmt, ap);
    va_end(ap);
    if (s->kn > (int)sizeof(s->kb)) s->kn = sizeof(s->kb);
    if (s->vn > (int)sizeof(s->vb)) s->vn = sizeof(s->vb);
}

static void kv_end(sec_t *s)
{
    if (strcmp(lv_label_get_text(s->k), s->kb)) lv_label_set_text(s->k, s->kb);
    if (strcmp(lv_label_get_text(s->v), s->vb)) lv_label_set_text(s->v, s->vb);
}

static void perf_refresh(void)
{
    char b[96];
    snprintf(b, sizeof(b), "CPU %d%%", stats.cpu.total_pct);
    lv_label_set_text(perf_cpu, b);
    for (int c = 0; c < 2; c++)
        for (int i = 0; i < CPU_HISTORY; i++) lv_chart_set_value_by_id(perf_chart, perf_ser[c], i, stats.hist[c][i]);
    lv_chart_refresh(perf_chart);
    long used = stats.mem.total_kb - stats.mem.avail_kb;
    snprintf(b, sizeof(b), "Memory: %ld of %ld MB in use", used / 1024, stats.mem.total_kb / 1024);
    lv_label_set_text(perf_mem, b);
    if (stats.mem.total_kb > 0) lv_bar_set_value(perf_mem_bar, (int)(used * 100 / stats.mem.total_kb), LV_ANIM_OFF);
}

static void perf_card(lv_obj_t *c)
{
    lv_obj_t *k = card(c, "PERFORMANCE");
    perf_cpu = label(k, F_HEAD, C_TEXT, "CPU --");
    perf_chart = lv_chart_create(k);
    lv_obj_remove_flag(perf_chart, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(perf_chart, LV_PCT(100), 150);
    lv_chart_set_type(perf_chart, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(perf_chart, CPU_HISTORY);
    lv_chart_set_range(perf_chart, LV_CHART_AXIS_PRIMARY_Y, 0, 100);
    lv_chart_set_div_line_count(perf_chart, 4, 0);
    lv_obj_set_style_bg_opa(perf_chart, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(perf_chart, 0, 0);
    lv_obj_set_style_line_color(perf_chart, lv_color_hex(C_BORDER), LV_PART_MAIN);
    lv_obj_set_style_size(perf_chart, 0, 0, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(perf_chart, 3, LV_PART_ITEMS);
    perf_ser[0] = lv_chart_add_series(perf_chart, lv_color_hex(C_ACCENT), LV_CHART_AXIS_PRIMARY_Y);
    perf_ser[1] = lv_chart_add_series(perf_chart, lv_color_hex(C_TEAL), LV_CHART_AXIS_PRIMARY_Y);
    label(k, F_SMALL, C_MUTED, "Core 0 blue, core 1 teal, the last 60 s");
    perf_mem = label(k, F_BODY, C_TEXT, "Memory");
    perf_mem_bar = lv_bar_create(k);
    lv_obj_remove_flag(perf_mem_bar, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(perf_mem_bar, LV_PCT(100), 12);
    lv_obj_set_style_bg_color(perf_mem_bar, lv_color_hex(C_SURFACE_2), LV_PART_MAIN);
    lv_obj_set_style_bg_color(perf_mem_bar, lv_color_hex(C_VIOLET), LV_PART_INDICATOR);
}

static void refresh(lv_timer_t *t)
{
    perf_refresh();
    char s1[32], s2[32], model[64], kern[64], host[64], compat[128] = "";
    sys_model(model, sizeof(model));
    sys_kernel(kern, sizeof(kern));
    sys_hostname(host, sizeof(host));
    FILE *f = fopen("/proc/device-tree/compatible", "r");
    if (f) {
        size_t n = fread(compat, 1, sizeof(compat) - 1, f);
        fclose(f);
        for (size_t i = 0; i + 1 < n; i++) if (!compat[i]) { compat[i] = ','; }
        compat[n] = 0;
    }
    fmt_uptime(stats.uptime, s1, sizeof(s1));
    kv_begin(&s_dev);
    kv(&s_dev, "Device", "%s", model);
    kv(&s_dev, "Compatible", "%s", compat);
    kv(&s_dev, "Kernel", "%s", kern);
    kv(&s_dev, "Host name", "%s", host);
    kv(&s_dev, "Up for", "%s", s1);
    kv_end(&s_dev);

    kv_begin(&s_cpu);
    kv(&s_cpu, "Cores", "%d, %d%% busy in all", stats.cpu.ncpu, stats.cpu.total_pct);
    for (int i = 0; i < stats.cpu.ncpu; i++) {
        char k[16];
        snprintf(k, sizeof(k), "Core %d", i);
        kv(&s_cpu, k, "%d%%", stats.cpu.cpu_pct[i]);
    }
    if (stats.cpu.freq_mhz) kv(&s_cpu, "Clock", "%d MHz", stats.cpu.freq_mhz);
    kv(&s_cpu, "Load", "%.2f   %.2f   %.2f", stats.load1, stats.load5, stats.load15);
    kv_end(&s_cpu);

    long rf = 0, rt = 0, tf = 0, tt = 0;
    sys_df("/", &rf, &rt);
    sys_df("/tmp", &tf, &tt);
    kv_begin(&s_mem);
    fmt_mb(stats.mem.total_kb, s1, sizeof(s1));
    kv(&s_mem, "Total", "%s", s1);
    fmt_mb(stats.mem.avail_kb, s1, sizeof(s1));
    kv(&s_mem, "Available", "%s", s1);
    fmt_mb(stats.mem.cached_kb, s1, sizeof(s1));
    kv(&s_mem, "Cached", "%s", s1);
    fmt_mb(rf, s1, sizeof(s1)); fmt_mb(rt, s2, sizeof(s2));
    if (rt > 0) kv(&s_mem, "Root (/)", "%s free of %s", s1, s2);
    else kv(&s_mem, "Root (/)", "in RAM (initramfs: no fixed size, it shares the memory above)");
    fmt_mb(tf, s1, sizeof(s1)); fmt_mb(tt, s2, sizeof(s2));
    kv(&s_mem, "/tmp", "%s free of %s", s1, s2);
    kv_end(&s_mem);

    const sys_battery_t *bt = &stats.bat;
    kv_begin(&s_bat);
    if (bt->present) {
        kv(&s_bat, "Charge", "%d%%", bt->capacity);
        kv(&s_bat, "Status", "%s", bt->status);
        kv(&s_bat, "Voltage", "%.3f V", bt->voltage_mv / 1000.0);
        kv(&s_bat, "Current", "%+d mA", bt->current_ma);
        kv(&s_bat, "Charger", "%s", bt->charger_online ? bt->charger_type : "not connected");
    } else {
        kv(&s_bat, "Battery", "none in /sys/class/power_supply");
    }
    kv_end(&s_bat);

    kv_begin(&s_net);
    for (int i = 0; i < stats.net.n; i++) {
        const sys_if_t *it = &stats.net.ifs[i];
        kv(&s_net, it->name, "%s%s%s%s", it->up ? "up" : "down", it->ipv4[0] ? ", " : "", it->ipv4,
           it->wireless ? ", wireless" : "");
    }
    if (stats.wifi_ssid[0]) kv(&s_net, "Wi-Fi", "%s, %d dBm", stats.wifi_ssid, stats.wifi_dbm);
    kv_end(&s_net);

    kv_begin(&s_disp);
    kv(&s_disp, "Framebuffer", "%s, %dx%d, %d bpp, stride %d, %s", app.fb.id, app.fb.width, app.fb.height,
       app.fb.bpp, app.fb.stride, fb_format_name(app.fb.format));
    if (app.have_touch) {
        kv(&s_disp, "Touchscreen", "%s (%s)", app.touch.name, app.touch.path);
        kv(&s_disp, "Touch range", "x %d..%d, y %d..%d, %s", app.touch.min_x, app.touch.max_x, app.touch.min_y,
           app.touch.max_y, app.touch.cal_from_file ? "calibrated" : "default calibration");
    } else {
        kv(&s_disp, "Touchscreen", "none");
    }
    if (app.backlight.present)
        kv(&s_disp, "Backlight", "%s, %d of %d", app.backlight.name, stats.brightness, app.backlight.max);
    else
        kv(&s_disp, "Backlight", "none");
    kv(&s_disp, "GPU", "%s", access("/dev/dri/card0", F_OK) == 0 ? "DRM device present, not used: software rendering"
                                                               : "none: software rendering");
    kv_end(&s_disp);

    kv_begin(&s_ui);
    kv(&s_ui, "Resident", "%.1f MB (peak %.1f MB)", app.self.rss_kb / 1024.0, app.self.hwm_kb / 1024.0);
    kv(&s_ui, "CPU", "%d%% of one core", app.self.cpu_pct);
    kv(&s_ui, "Frames", "%.1f /s, %.1f ms each (max %.1f)", app.m.fps, app.m.frame_ms_avg, app.m.frame_ms_max);
    kv(&s_ui, "Touch latency", "%.1f ms (max %.1f, %d samples)", app.m.latency_ms_avg, app.m.latency_ms_max,
       app.m.latency_samples);
    kv(&s_ui, "Drawn", "%lu frames, %.1f Mpx since start", app.m.frames, app.m.px_flushed / 1e6);
    kv_end(&s_ui);
}

static void build(void)
{
    scr = theme_screen();
    lv_obj_t *c = subscreen(scr, "System information", back);
    perf_card(c);
    section(c, "DEVICE", &s_dev);
    section(c, "PROCESSOR", &s_cpu);
    section(c, "MEMORY AND STORAGE", &s_mem);
    section(c, "BATTERY", &s_bat);
    section(c, "NETWORK", &s_net);
    section(c, "DISPLAY AND INPUT", &s_disp);
    section(c, "SLATE OS SHELL", &s_ui);
    timer = lv_timer_create(refresh, 2000, NULL);
}

void ui_show_sysinfo(void)
{
    if (!scr) build();
    screen_opened(&origin, scr);
    refresh(timer);
    lv_timer_resume(timer);
    lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_MOVE_LEFT, app_anim_ms(220), 0, false);
}

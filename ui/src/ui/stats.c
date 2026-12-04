#include "ui/stats.h"

#include "app.h"
#include "sys/proc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

stats_t stats;
static bool iw_busy;
static int iw_countdown;

static void iw_done(int status, const char *out, void *user)
{
    iw_busy = false;
    stats.wifi_known = true;
    const char *p = strstr(out, "SSID: ");
    if (status == 0 && p) {
        p += 6;
        int n = 0;
        while (p[n] && p[n] != '\n' && n < (int)sizeof(stats.wifi_ssid) - 1) n++;
        memcpy(stats.wifi_ssid, p, n);
        stats.wifi_ssid[n] = 0;
        const char *s = strstr(out, "signal: ");
        stats.wifi_dbm = s ? atoi(s + 8) : 0;
    } else {
        stats.wifi_ssid[0] = 0;
        stats.wifi_dbm = 0;
    }
}

void stats_sample(void)
{
    sys_mem(&stats.mem);
    sys_cpu(&stats.cpu);
    sys_battery(&stats.bat);
    sys_net(&stats.net);
    stats.uptime = sys_uptime();
    sys_loadavg(&stats.load1, &stats.load5, &stats.load15);
    stats.brightness = sys_backlight_get(&app.backlight);
    /* the SSID needs iw (nl80211); every 10 s, in the background */
    if (--iw_countdown <= 0 && !iw_busy) {
        iw_countdown = 10;
        bool have_wlan = false;
        for (int i = 0; i < stats.net.n; i++)
            if (stats.net.ifs[i].wireless) have_wlan = true;
        if (have_wlan && proc_run("iw dev wlan0 link 2>&1", iw_done, NULL) == 0) iw_busy = true;
    }
    for (int c = 0; c < 2; c++) {
        memmove(stats.hist[c], stats.hist[c] + 1, (CPU_HISTORY - 1) * sizeof(int));
        stats.hist[c][CPU_HISTORY - 1] = c < stats.cpu.ncpu ? stats.cpu.cpu_pct[c] : 0;
    }
    stats.seq++;
}

static void tick(lv_timer_t *t) { stats_sample(); }

void stats_start(void)
{
    stats_sample();
    lv_timer_create(tick, 1000, NULL);
}

void fmt_uptime(double s, char *buf, int len)
{
    long m = (long)(s / 60);
    if (m < 60) snprintf(buf, len, "%ld min", m);
    else if (m < 24 * 60) snprintf(buf, len, "%ld h %02ld min", m / 60, m % 60);
    else snprintf(buf, len, "%ld d %ld h", m / 1440, (m % 1440) / 60);
}

void fmt_mb(long kb, char *buf, int len)
{
    if (kb >= 10 * 1024) snprintf(buf, len, "%ld MB", kb / 1024);
    else snprintf(buf, len, "%.1f MB", kb / 1024.0);
}

const char *battery_symbol(int pct, bool charging)
{
    if (charging) return LV_SYMBOL_CHARGE;
    if (pct >= 85) return LV_SYMBOL_BATTERY_FULL;
    if (pct >= 60) return LV_SYMBOL_BATTERY_3;
    if (pct >= 35) return LV_SYMBOL_BATTERY_2;
    if (pct >= 12) return LV_SYMBOL_BATTERY_1;
    return LV_SYMBOL_BATTERY_EMPTY;
}

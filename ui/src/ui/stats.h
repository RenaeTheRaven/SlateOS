/* One sample of the system a second, shared by every screen. */
#ifndef CASCADIA_UI_STATS_H
#define CASCADIA_UI_STATS_H

#include "sys/sysinfo.h"

#define CPU_HISTORY 60

typedef struct {
    sys_mem_t mem;
    sys_cpu_t cpu;
    sys_battery_t bat;
    sys_net_t net;
    double uptime;
    double load1, load5, load15;
    char wifi_ssid[40];         /* "" when not associated */
    int wifi_dbm;
    bool wifi_known;            /* iw has answered at least once */
    int brightness;             /* raw, -1 none */
    unsigned long seq;          /* bumps with every sample */
    /* per core, the last CPU_HISTORY samples, oldest first */
    int hist[2][CPU_HISTORY];
} stats_t;

extern stats_t stats;

void stats_start(void);         /* first sample, and the timers */
void stats_sample(void);        /* now, outside the timer */

/* text helpers */
void fmt_uptime(double s, char *buf, int len);
void fmt_mb(long kb, char *buf, int len);
const char *battery_symbol(int pct, bool charging);

#endif

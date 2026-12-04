/* What the system says about itself, from /proc and /sys: no daemons. */
#ifndef CASCADIA_SYS_SYSINFO_H
#define CASCADIA_SYS_SYSINFO_H

#include <stdbool.h>
#include <stdint.h>

#define SYS_MAX_CPUS 8
#define SYS_MAX_IFS 6

typedef struct {
    long total_kb, avail_kb, free_kb, cached_kb;
} sys_mem_t;

typedef struct {
    int ncpu;
    int total_pct;                  /* all CPUs, since the last sample */
    int cpu_pct[SYS_MAX_CPUS];
    int freq_mhz;                   /* cpu0, 0 if not known */
} sys_cpu_t;

typedef struct {
    long rss_kb;
    long hwm_kb;
    int cpu_pct;                    /* of one CPU, since the last sample */
    unsigned threads;
} sys_self_t;

typedef struct {
    bool present;
    int capacity;                   /* % */
    char status[24];                /* Charging, Discharging, Full, ... */
    int voltage_mv;
    int current_ma;                 /* + into the battery */
    bool charger_online;
    char charger_type[16];
} sys_battery_t;

typedef struct {
    char name[16];
    bool up;
    char ipv4[20];
    bool wireless;
} sys_if_t;

typedef struct {
    int n;
    sys_if_t ifs[SYS_MAX_IFS];
} sys_net_t;

typedef struct {
    bool present;
    char name[48];
    int max;
} sys_backlight_t;

void sys_mem(sys_mem_t *m);
void sys_cpu(sys_cpu_t *c);         /* differences since the previous call */
void sys_self(sys_self_t *s);       /* the same, for this process */
void sys_battery(sys_battery_t *b);
void sys_net(sys_net_t *n);
double sys_uptime(void);
void sys_loadavg(double *l1, double *l5, double *l15);
void sys_model(char *buf, int len);         /* device tree model, or uname */
void sys_kernel(char *buf, int len);        /* uname -sr */
void sys_hostname(char *buf, int len);
/* free and total of the filesystem holding path, in kB */
bool sys_df(const char *path, long *free_kb, long *total_kb);

bool sys_backlight_find(sys_backlight_t *b);
int sys_backlight_get(const sys_backlight_t *b);
int sys_backlight_set(const sys_backlight_t *b, int value);

#endif

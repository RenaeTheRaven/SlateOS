#include "sys/sysinfo.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <unistd.h>

static int read_str(const char *path, char *buf, int len)
{
    FILE *f = fopen(path, "r");
    if (!f) { buf[0] = 0; return -1; }
    int n = (int)fread(buf, 1, len - 1, f);
    fclose(f);
    if (n < 0) n = 0;
    buf[n] = 0;
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' || buf[n - 1] == ' ')) buf[--n] = 0;
    return n;
}

static long read_long(const char *path, long def)
{
    char b[32];
    if (read_str(path, b, sizeof(b)) <= 0) return def;
    return strtol(b, NULL, 10);
}

void sys_mem(sys_mem_t *m)
{
    memset(m, 0, sizeof(*m));
    FILE *f = fopen("/proc/meminfo", "r");
    char line[128];
    if (!f) return;
    while (fgets(line, sizeof(line), f)) {
        long v;
        if (sscanf(line, "MemTotal: %ld", &v) == 1) m->total_kb = v;
        else if (sscanf(line, "MemAvailable: %ld", &v) == 1) m->avail_kb = v;
        else if (sscanf(line, "MemFree: %ld", &v) == 1) m->free_kb = v;
        else if (sscanf(line, "Cached: %ld", &v) == 1) m->cached_kb = v;
    }
    fclose(f);
}

void sys_cpu(sys_cpu_t *c)
{
    static unsigned long long prev_busy[SYS_MAX_CPUS + 1], prev_all[SYS_MAX_CPUS + 1];
    FILE *f = fopen("/proc/stat", "r");
    char line[256];
    memset(c, 0, sizeof(*c));
    if (!f) return;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "cpu", 3)) break;
        int idx;
        unsigned long long u, n, s, i, w, irq, sirq, st;
        u = n = s = i = w = irq = sirq = st = 0;
        if (line[3] == ' ') {
            idx = SYS_MAX_CPUS;
            sscanf(line + 3, "%llu %llu %llu %llu %llu %llu %llu %llu", &u, &n, &s, &i, &w, &irq, &sirq, &st);
        } else {
            int cpu;
            if (sscanf(line + 3, "%d %llu %llu %llu %llu %llu %llu %llu %llu", &cpu, &u, &n, &s, &i, &w, &irq,
                       &sirq, &st) < 5 || cpu < 0 || cpu >= SYS_MAX_CPUS)
                continue;
            idx = cpu;
            if (cpu + 1 > c->ncpu) c->ncpu = cpu + 1;
        }
        unsigned long long busy = u + n + s + irq + sirq + st, all = busy + i + w;
        unsigned long long db = busy - prev_busy[idx], da = all - prev_all[idx];
        int pct = da ? (int)(100 * db / da) : 0;
        prev_busy[idx] = busy;
        prev_all[idx] = all;
        if (idx == SYS_MAX_CPUS) c->total_pct = pct;
        else c->cpu_pct[idx] = pct;
    }
    fclose(f);
    long khz = read_long("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", 0);
    c->freq_mhz = (int)(khz / 1000);
}

void sys_self(sys_self_t *s)
{
    static unsigned long long prev_ticks;
    static double prev_t;
    memset(s, 0, sizeof(*s));
    FILE *f = fopen("/proc/self/status", "r");
    char line[128];
    if (f) {
        while (fgets(line, sizeof(line), f)) {
            sscanf(line, "VmRSS: %ld", &s->rss_kb);
            sscanf(line, "VmHWM: %ld", &s->hwm_kb);
            sscanf(line, "Threads: %u", &s->threads);
        }
        fclose(f);
    }
    char st[1024];
    if (read_str("/proc/self/stat", st, sizeof(st)) > 0) {
        char *p = strrchr(st, ')');
        unsigned long ut = 0, stt = 0;
        /* fields after the command: state(3) ... utime(14) stime(15) */
        if (p && sscanf(p + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", &ut, &stt) == 2) {
            double t = sys_uptime();
            unsigned long long ticks = ut + stt;
            long hz = sysconf(_SC_CLK_TCK);
            if (prev_t > 0 && t > prev_t && hz > 0)
                s->cpu_pct = (int)(100.0 * (double)(ticks - prev_ticks) / hz / (t - prev_t) + 0.5);
            prev_ticks = ticks;
            prev_t = t;
        }
    }
}

void sys_battery(sys_battery_t *b)
{
    memset(b, 0, sizeof(*b));
    DIR *d = opendir("/sys/class/power_supply");
    struct dirent *e;
    char p[300], v[64];
    while (d && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof(p), "/sys/class/power_supply/%s/type", e->d_name);
        read_str(p, v, sizeof(v));
        if (!strcmp(v, "Battery") && !b->present) {
            snprintf(p, sizeof(p), "/sys/class/power_supply/%s/present", e->d_name);
            if (read_long(p, 1) == 0) continue;
            b->present = true;
            snprintf(p, sizeof(p), "/sys/class/power_supply/%s/capacity", e->d_name);
            b->capacity = (int)read_long(p, -1);
            snprintf(p, sizeof(p), "/sys/class/power_supply/%s/status", e->d_name);
            read_str(p, b->status, sizeof(b->status));
            snprintf(p, sizeof(p), "/sys/class/power_supply/%s/voltage_now", e->d_name);
            b->voltage_mv = (int)(read_long(p, 0) / 1000);
            snprintf(p, sizeof(p), "/sys/class/power_supply/%s/current_now", e->d_name);
            b->current_ma = (int)(read_long(p, 0) / 1000);
        } else if (strcmp(v, "Battery")) {
            snprintf(p, sizeof(p), "/sys/class/power_supply/%s/online", e->d_name);
            if (read_long(p, 0) > 0) {
                b->charger_online = true;
                snprintf(b->charger_type, sizeof(b->charger_type), "%s", v);
            }
        }
    }
    if (d) closedir(d);
}

void sys_net(sys_net_t *n)
{
    memset(n, 0, sizeof(*n));
    DIR *d = opendir("/sys/class/net");
    struct dirent *e;
    char p[300], v[32];
    while (d && (e = readdir(d)) && n->n < SYS_MAX_IFS) {
        if (e->d_name[0] == '.' || !strcmp(e->d_name, "lo")) continue;
        sys_if_t *i = &n->ifs[n->n++];
        snprintf(i->name, sizeof(i->name), "%s", e->d_name);
        snprintf(p, sizeof(p), "/sys/class/net/%s/operstate", e->d_name);
        read_str(p, v, sizeof(v));
        char fl[16];
        snprintf(p, sizeof(p), "/sys/class/net/%s/flags", e->d_name);
        read_str(p, fl, sizeof(fl));
        long flags = strtol(fl, NULL, 0);
        i->up = !strcmp(v, "up") || (!strcmp(v, "unknown") && (flags & IFF_UP));
        snprintf(p, sizeof(p), "/sys/class/net/%s/wireless", e->d_name);
        struct stat sb;
        i->wireless = stat(p, &sb) == 0;
    }
    if (d) closedir(d);
    struct ifaddrs *ifa, *a;
    if (getifaddrs(&ifa) == 0) {
        for (a = ifa; a; a = a->ifa_next) {
            if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET) continue;
            for (int k = 0; k < n->n; k++)
                if (!strcmp(n->ifs[k].name, a->ifa_name))
                    inet_ntop(AF_INET, &((struct sockaddr_in *)a->ifa_addr)->sin_addr, n->ifs[k].ipv4,
                              sizeof(n->ifs[k].ipv4));
        }
        freeifaddrs(ifa);
    }
}

double sys_uptime(void)
{
    char b[64];
    if (read_str("/proc/uptime", b, sizeof(b)) <= 0) return 0;
    return strtod(b, NULL);
}

void sys_loadavg(double *l1, double *l5, double *l15)
{
    char b[128];
    *l1 = *l5 = *l15 = 0;
    if (read_str("/proc/loadavg", b, sizeof(b)) > 0) sscanf(b, "%lf %lf %lf", l1, l5, l15);
}

void sys_model(char *buf, int len)
{
    if (read_str("/proc/device-tree/model", buf, len) > 0) return;
    struct utsname u;
    uname(&u);
    snprintf(buf, len, "%s", u.machine);
}

void sys_kernel(char *buf, int len)
{
    struct utsname u;
    uname(&u);
    snprintf(buf, len, "%s %s", u.sysname, u.release);
}

void sys_hostname(char *buf, int len)
{
    if (gethostname(buf, len) != 0) snprintf(buf, len, "?");
}

bool sys_df(const char *path, long *free_kb, long *total_kb)
{
    struct statvfs s;
    if (statvfs(path, &s) != 0) return false;
    *free_kb = (long)((unsigned long long)s.f_bavail * s.f_frsize / 1024);
    *total_kb = (long)((unsigned long long)s.f_blocks * s.f_frsize / 1024);
    return true;
}

bool sys_backlight_find(sys_backlight_t *b)
{
    memset(b, 0, sizeof(*b));
    DIR *d = opendir("/sys/class/backlight");
    struct dirent *e;
    while (d && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[300];
        snprintf(p, sizeof(p), "/sys/class/backlight/%s/max_brightness", e->d_name);
        long max = read_long(p, 0);
        if (max <= 0) continue;
        snprintf(b->name, sizeof(b->name), "%s", e->d_name);
        b->max = (int)max;
        b->present = true;
        break;
    }
    if (d) closedir(d);
    return b->present;
}

int sys_backlight_get(const sys_backlight_t *b)
{
    char p[300];
    if (!b->present) return -1;
    snprintf(p, sizeof(p), "/sys/class/backlight/%s/brightness", b->name);
    return (int)read_long(p, -1);
}

int sys_backlight_set(const sys_backlight_t *b, int value)
{
    char p[300];
    if (!b->present) return -1;
    /* never all the way off from a slider: a black screen is not a setting
     * anybody can find their way back from by touch */
    int floor = b->max / 20 > 0 ? b->max / 20 : 1;
    if (value < floor) value = floor;
    if (value > b->max) value = b->max;
    snprintf(p, sizeof(p), "/sys/class/backlight/%s/brightness", b->name);
    FILE *f = fopen(p, "w");
    if (!f) return -1;
    fprintf(f, "%d\n", value);
    return fclose(f) == 0 ? value : -1;
}

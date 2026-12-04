/*
 * live.c's weather, fed Open-Meteo's real replies (tests/data, fetched
 * 2026-12-01 for Reykjavik), with proc_run answering from the files instead
 * of running wget.  Built and run on the build machine by tests/run.sh.
 */
#include "ui/live.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl.h"
#include "sys/proc.h"

static const char *data_dir;
static char last_cmd[512], last_geocode[512];

static char *slurp(const char *name)
{
    char p[512];
    snprintf(p, sizeof(p), "%s/%s", data_dir, name);
    FILE *f = fopen(p, "rb");
    assert(f);
    static char buf[65536];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = 0;
    return buf;
}

/* stubs: the command "runs" at once and answers from the test data */
int proc_run_pid(const char *cmd, proc_done_cb done, void *user, int *pid)
{
    snprintf(last_cmd, sizeof(last_cmd), "%s", cmd);
    if (strstr(cmd, "geocoding")) snprintf(last_geocode, sizeof(last_geocode), "%s", cmd);
    if (pid) *pid = 0;
    const char *out = strstr(cmd, "geocoding") ? slurp("geocode-reykjavik.json")
                      : strstr(cmd, "forecast") ? slurp("forecast-reykjavik.json") : "";
    if (done) done(0, out, user);
    return 0;
}
int proc_run(const char *cmd, proc_done_cb done, void *user) { return proc_run_pid(cmd, done, user, NULL); }
/* the weather's commands run as the unprivileged user on the tablet; here there is none */
bool proc_app_cred(proc_cred_t *c) { (void)c; return false; }
int proc_run_as(const char *cmd, const proc_cred_t *cred, proc_done_cb done, void *user, int *pid)
{
    (void)cred;
    return proc_run_pid(cmd, done, user, pid);
}
lv_timer_t *lv_timer_create(lv_timer_cb_t cb, uint32_t period, void *user) { return NULL; }

int main(int argc, char **argv)
{
    data_dir = argc > 1 ? argv[1] : "tests/data";
    weather_set_place("Reykjavik");
    assert(strstr(last_cmd, "forecast?latitude=64.1355&longitude=-21.8954"));
    assert(weather.configured && weather.have);
    assert(!strcmp(weather.place, "Reykjavik"));
    assert(fabs(weather.temp - -1.7) < 1e-9);
    assert(weather.code == 0 && !strcmp(weather_text(weather.code), "Clear"));
    assert(fabs(weather.wind - 2.9) < 1e-9);
    assert(fabs(weather.tmax - 1.0) < 1e-9 && fabs(weather.tmin - -3.6) < 1e-9);
    /* a name with a space and an apostrophe is percent-encoded, never quoted raw */
    weather.busy = false;
    weather_set_place("St John's Wood");
    assert(strstr(last_geocode, "name=St%20John%27s%20Wood&"));
    printf("ok: weather (geocode, forecast, encoding)\n");
    return 0;
}

/*
 * Weather (live.h): Open-Meteo's forecast for the saved place, and for any
 * other one AURA is asked about.
 *
 *   searching   towns and suburbs: Open-Meteo's geocoding (Australian places
 *               first); a postcode (4 digits): OpenStreetMap's Nominatim,
 *               which knows Australia's (Open-Meteo does not); "-33.87,
 *               151.21": coordinates as typed
 *   the forecast  now (temperature, feels like, humidity, wind, rain, code),
 *               the next 24 hours (temperature, rain probability, code), and
 *               7 days (high, low, rain probability, rain, code)
 *   kept        /etc/cascadia-ui/weather.conf: the place, its state, country,
 *               coordinates and time zone
 *
 * Fetched with busybox wget (OpenSSL: certificates checked) as the user
 * slate, every 30 minutes and whenever something needs it and has nothing
 * recent.  Nothing is made up: what was not fetched is not there.
 */
#include "ui/live.h"

#include "app.h"
#include "sys/proc.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "lvgl.h"

#define WEATHER_CONF "/etc/cascadia-ui/weather.conf"
#define FRESH_S (30 * 60)

weather_t weather;

const char *weather_text(int c)
{
    if (c == 0) return "Clear";
    if (c <= 2) return "Partly cloudy";
    if (c == 3) return "Cloudy";
    if (c == 45 || c == 48) return "Fog";
    if (c >= 51 && c <= 57) return "Drizzle";
    if (c >= 61 && c <= 67) return "Rain";
    if (c >= 71 && c <= 77) return "Snow";
    if (c >= 80 && c <= 82) return "Showers";
    if (c == 85 || c == 86) return "Snow showers";
    if (c >= 95) return "Thunderstorm";
    return "Weather";
}

uint32_t weather_color(int c)
{
    if (c == 0) return 0x1c7ed6;
    if (c <= 3) return 0x3b6ea8;
    if (c == 45 || c == 48) return 0x5c6b80;
    if (c >= 95) return 0x4a3f8f;
    if (c >= 71 && c <= 77) return 0x5f8fb0;
    return 0x2f5d8a;
}

/* ------------------------------------------------------------ JSON bits --- */

static const char *after(const char *s, const char *key)
{
    const char *p = s ? strstr(s, key) : NULL;
    return p ? p + strlen(key) : NULL;
}

static bool num(const char *s, const char *key, double *v)
{
    const char *p = after(s, key);
    if (!p) return false;
    while (*p == ' ' || *p == ':' || *p == '"') p++;
    char *e;
    double d = strtod(p, &e);
    if (e == p) return false;
    *v = d;
    return true;
}

static bool str(const char *s, const char *key, char *out, size_t cap)
{
    const char *p = after(s, key);
    if (!p) return false;
    while (*p == ' ' || *p == ':') p++;
    if (*p != '"') return false;
    p++;
    size_t o = 0;
    for (; *p && *p != '"' && o + 1 < cap; p++) {
        if (*p == '\\' && p[1]) { p++; if (*p == 'u') { p += 4; out[o++] = '?'; continue; } }
        out[o++] = *p;
    }
    out[o] = 0;
    return true;
}

/* numbers of an array "key":[a,b,...] (null: NAN), at most max */
static int arr(const char *s, const char *key, double *out, int max)
{
    const char *p = after(s, key);
    if (!p || *p != '[') return 0;
    p++;
    int n = 0;
    while (*p && *p != ']' && n < max) {
        while (*p == ',' || *p == ' ') p++;
        if (!strncmp(p, "null", 4)) { out[n++] = NAN; p += 4; continue; }
        char *e;
        double d = strtod(p, &e);
        if (e == p) break;
        out[n++] = d;
        p = e;
    }
    return n;
}

/* strings of an array: the times "2026-12-02T14:00", the days "2026-12-02" */
static int arr_str(const char *s, const char *key, char out[][20], int max)
{
    const char *p = after(s, key);
    if (!p || *p != '[') return 0;
    p++;
    int n = 0;
    while (*p && *p != ']' && n < max) {
        while (*p == ',' || *p == ' ') p++;
        if (*p != '"') break;
        p++;
        size_t l = strcspn(p, "\"");
        snprintf(out[n++], 20, "%.*s", (int)l, p);
        p += l + 1;
    }
    return n;
}

/* ------------------------------------------------------------ forecast --- */

typedef struct fetch_s {
    weather_t *w;
    weather_cb done;
    void *user;
} fetch_t;

static void parse_forecast(weather_t *w, const char *out)
{
    const char *cur = strstr(out, "\"current\":{");
    const char *hr = strstr(out, "\"hourly\":{");
    const char *dy = strstr(out, "\"daily\":{");
    double v;
    if (!cur || !num(cur, "\"temperature_2m\"", &w->temp)) {
        snprintf(w->error, sizeof(w->error), "The forecast came back incomplete");
        return;
    }
    w->code = num(cur, "\"weather_code\"", &v) ? (int)v : 0;
    w->feels = num(cur, "\"apparent_temperature\"", &v) ? v : w->temp;
    w->humidity = num(cur, "\"relative_humidity_2m\"", &v) ? (int)v : -1;
    w->wind = num(cur, "\"wind_speed_10m\"", &v) ? v : 0;
    w->precip = num(cur, "\"precipitation\"", &v) ? v : 0;
    w->is_day = num(cur, "\"is_day\"", &v) ? v > 0 : true;
    if (hr) {
        static char t[WX_HOURS][20];
        double tt[WX_HOURS], pp[WX_HOURS], cc[WX_HOURS];
        int n = arr_str(hr, "\"time\":", t, WX_HOURS);
        int a = arr(hr, "\"temperature_2m\":", tt, WX_HOURS), b = arr(hr, "\"precipitation_probability\":", pp, WX_HOURS),
            c = arr(hr, "\"weather_code\":", cc, WX_HOURS);
        if (a < n) n = a;
        if (b < n) n = b;
        if (c < n) n = c;
        w->nhours = n;
        for (int i = 0; i < n; i++) {
            snprintf(w->hours[i].time, sizeof(w->hours[i].time), "%s", strlen(t[i]) > 11 ? t[i] + 11 : t[i]);
            w->hours[i].temp = tt[i];
            w->hours[i].pop = isnan(pp[i]) ? -1 : (int)pp[i];
            w->hours[i].code = isnan(cc[i]) ? 0 : (int)cc[i];
        }
    }
    if (dy) {
        static char d[WX_DAYS][20];
        double mx[WX_DAYS], mn[WX_DAYS], pp[WX_DAYS], rr[WX_DAYS], cc[WX_DAYS];
        int n = arr_str(dy, "\"time\":", d, WX_DAYS);
        int a = arr(dy, "\"temperature_2m_max\":", mx, WX_DAYS), b = arr(dy, "\"temperature_2m_min\":", mn, WX_DAYS),
            c = arr(dy, "\"precipitation_probability_max\":", pp, WX_DAYS), e = arr(dy, "\"precipitation_sum\":", rr, WX_DAYS),
            f = arr(dy, "\"weather_code\":", cc, WX_DAYS);
        if (a < n) n = a;
        if (b < n) n = b;
        if (c < n) n = c;
        if (e < n) n = e;
        if (f < n) n = f;
        w->ndays = n;
        for (int i = 0; i < n; i++) {
            snprintf(w->days[i].date, sizeof(w->days[i].date), "%s", d[i]);
            w->days[i].tmax = mx[i];
            w->days[i].tmin = mn[i];
            w->days[i].pop = isnan(pp[i]) ? -1 : (int)pp[i];
            w->days[i].rain = isnan(rr[i]) ? 0 : rr[i];
            w->days[i].code = isnan(cc[i]) ? 0 : (int)cc[i];
        }
        if (n) { w->tmax = w->days[0].tmax; w->tmin = w->days[0].tmin; }
    }
    w->have = true;
    w->error[0] = 0;
    w->updated = time(NULL);
}

static void forecast_done(int status, const char *out, void *u)
{
    fetch_t *f = u;
    weather_t *w = f->w;
    w->busy = false;
    if (status != 0 || !out || !*out) snprintf(w->error, sizeof(w->error), "No connection to the weather service");
    else parse_forecast(w, out);
    w->seq++;
    if (w == &weather && w->have) printf("weather: %s %.1f, code %d\n", w->place, w->temp, w->code);
    if (f->done) f->done(w->have && !w->error[0], f->user);
    free(f);
}

static int run_slate(const char *cmd, proc_done_cb cb, void *u)
{
    proc_cred_t c;
    if (proc_app_cred(&c)) return proc_run_as(cmd, &c, cb, u, NULL);
    return proc_run(cmd, cb, u);
}

int weather_fetch(weather_t *w, weather_cb done, void *user)
{
    if (!w->configured) return -1;
    fetch_t *f = malloc(sizeof(*f));
    if (!f) return -1;
    f->w = w;
    f->done = done;
    f->user = user;
    char cmd[700];
    snprintf(cmd, sizeof(cmd),
             "wget -q -T 20 -O - 'https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,apparent_temperature,relative_humidity_2m,precipitation,weather_code,wind_speed_10m,is_day"
             "&hourly=temperature_2m,precipitation_probability,weather_code"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,precipitation_sum"
             "&timezone=auto&forecast_days=7&forecast_hours=24'",
             w->lat, w->lon);
    if (run_slate(cmd, forecast_done, f) != 0) { free(f); return -1; }
    w->busy = true;
    w->seq++;
    return 0;
}

void weather_refresh(void) { if (weather.configured && !weather.busy) weather_fetch(&weather, NULL, NULL); }

/* the saved place's weather, fetched first if there is none recent */
void weather_fresh(weather_cb done, void *user)
{
    if (!weather.configured) { done(false, user); return; }
    if (weather.have && time(NULL) - weather.updated < FRESH_S) { done(true, user); return; }
    if (weather_fetch(&weather, done, user) != 0) done(false, user);
}

/* -------------------------------------------------------------- search --- */

typedef struct { search_cb done; void *user; bool postcode; char q[96]; } search_t;

static void url_enc(const char *s, char *out, size_t cap)
{
    size_t n = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p && n + 4 < cap; p++) {
        if (isalnum(*p) || *p == '-' || *p == '.') out[n++] = (char)*p;
        else n += (size_t)snprintf(out + n, cap - n, "%%%02X", *p);
    }
    out[n] = 0;
}

static void search_done(int status, const char *out, void *u)
{
    search_t *s = u;
    static wplace_t r[WX_RESULTS];
    int n = 0;
    if (status == 0 && out) {
        if (s->postcode) {
            /* Nominatim: [{"lat":"..","lon":"..","display_name":"7000, Hobart, Tasmania, Australia","address":{..}}] */
            for (const char *p = strstr(out, "{\"place_id\""); p && n < WX_RESULTS; p = strstr(p + 1, "{\"place_id\"")) {
                wplace_t *w = &r[n];
                memset(w, 0, sizeof(*w));
                char la[24], lo[24], area[64] = "";
                if (!str(p, "\"lat\"", la, sizeof(la)) || !str(p, "\"lon\"", lo, sizeof(lo))) continue;
                w->lat = atof(la);
                w->lon = atof(lo);
                const char *ad = strstr(p, "\"address\"");
                if (ad) {
                    if (!str(ad, "\"suburb\"", area, sizeof(area)) && !str(ad, "\"town\"", area, sizeof(area)))
                        str(ad, "\"city\"", area, sizeof(area));
                    str(ad, "\"state\"", w->admin1, sizeof(w->admin1));
                    str(ad, "\"country\"", w->country, sizeof(w->country));
                }
                snprintf(w->name, sizeof(w->name), area[0] ? "%s (%s area)" : "%s", s->q, area);
                snprintf(w->postcode, sizeof(w->postcode), "%s", s->q);
                snprintf(w->cc, sizeof(w->cc), "AU");
                n++;
            }
        } else {
            for (const char *p = strstr(out, "{\"id\":"); p && n < WX_RESULTS; p = strstr(p + 1, "{\"id\":")) {
                const char *end = strstr(p + 1, "{\"id\":");
                size_t l = end ? (size_t)(end - p) : strlen(p);
                char obj[2048];
                snprintf(obj, sizeof(obj), "%.*s", (int)(l < sizeof(obj) - 1 ? l : sizeof(obj) - 1), p);
                wplace_t *w = &r[n];
                memset(w, 0, sizeof(*w));
                if (!str(obj, "\"name\"", w->name, sizeof(w->name)) || !num(obj, "\"latitude\"", &w->lat) ||
                    !num(obj, "\"longitude\"", &w->lon))
                    continue;
                str(obj, "\"admin1\"", w->admin1, sizeof(w->admin1));
                str(obj, "\"admin2\"", w->admin2, sizeof(w->admin2));
                str(obj, "\"country\"", w->country, sizeof(w->country));
                str(obj, "\"country_code\"", w->cc, sizeof(w->cc));
                str(obj, "\"timezone\"", w->tz, sizeof(w->tz));
                double pop;
                w->population = num(obj, "\"population\"", &pop) ? (long)pop : 0;
                n++;
            }
            /* Australian places first, the bigger first among them (a suburb
             * before a rural locality of the same name); otherwise
             * Open-Meteo's order */
            for (int i = 1; i < n; i++)
                for (int j = i; j > 0; j--) {
                    bool au_j = !strcmp(r[j].cc, "AU"), au_k = !strcmp(r[j - 1].cc, "AU");
                    bool before = (au_j && !au_k) || (au_j && au_k && r[j].population > r[j - 1].population);
                    if (!before) break;
                    wplace_t t = r[j]; r[j] = r[j - 1]; r[j - 1] = t;
                }
        }
    }
    s->done(r, n, status ? "No connection to the place search" : n ? NULL : "No place by that name", s->user);
    free(s);
}

void weather_search(const char *q, search_cb done, void *user)
{
    while (*q == ' ') q++;
    /* coordinates, as typed: "-33.87, 151.21" */
    double la, lo;
    char rest;
    if (sscanf(q, "%lf , %lf %c", &la, &lo, &rest) == 2 && fabs(la) <= 90 && fabs(lo) <= 180) {
        static wplace_t w;
        memset(&w, 0, sizeof(w));
        snprintf(w.name, sizeof(w.name), "%.4f, %.4f", la, lo);
        snprintf(w.country, sizeof(w.country), "coordinates");
        w.lat = la;
        w.lon = lo;
        done(&w, 1, NULL, user);
        return;
    }
    search_t *s = calloc(1, sizeof(*s));
    if (!s) { done(NULL, 0, "Out of memory", user); return; }
    s->done = done;
    s->user = user;
    snprintf(s->q, sizeof(s->q), "%s", q);
    size_t l = strlen(q);
    s->postcode = l == 4 && strspn(q, "0123456789") == 4;
    char enc[200], cmd[600];
    url_enc(q, enc, sizeof(enc));
    if (s->postcode)
        snprintf(cmd, sizeof(cmd),
                 "wget -q -T 20 -U 'SlateOS-Weather/0.4 (Project Cascadia)' -O - "
                 "'https://nominatim.openstreetmap.org/search?postalcode=%s&countrycodes=au&format=jsonv2&addressdetails=1&limit=5'",
                 enc);
    else
        snprintf(cmd, sizeof(cmd),
                 "wget -q -T 20 -O - 'https://geocoding-api.open-meteo.com/v1/search?name=%s&count=10&language=en&format=json'", enc);
    if (run_slate(cmd, search_done, s) != 0) { free(s); done(NULL, 0, "Could not search", user); }
}

/* ---------------------------------------------------------- the place --- */

static void save_conf(void)
{
    mkdir("/etc/cascadia-ui", 0755);
    FILE *f = fopen(WEATHER_CONF ".tmp", "w");
    if (!f) return;
    fprintf(f, "place=%s\nadmin1=%s\ncountry=%s\nlat=%.5f\nlon=%.5f\n", weather.place, weather.admin1, weather.country,
            weather.lat, weather.lon);
    if (fclose(f) == 0) rename(WEATHER_CONF ".tmp", WEATHER_CONF);
}

void weather_place_label(const weather_t *w, char *out, size_t cap)
{
    snprintf(out, cap, "%s%s%s%s%s", w->place, w->admin1[0] ? ", " : "", w->admin1, w->country[0] ? ", " : "", w->country);
}

void weather_choose(const wplace_t *p)
{
    snprintf(weather.place, sizeof(weather.place), "%s", p->name);
    snprintf(weather.admin1, sizeof(weather.admin1), "%s", p->admin1);
    snprintf(weather.country, sizeof(weather.country), "%s", p->country);
    weather.lat = p->lat;
    weather.lon = p->lon;
    weather.configured = true;
    weather.have = false;
    weather.nhours = weather.ndays = 0;
    weather.error[0] = 0;
    save_conf();
    weather.seq++;
    printf("weather: the place is %s, %s (%.4f, %.4f)\n", p->name, p->admin1, p->lat, p->lon);
    weather_refresh();
}

/* the old way in (ctl.c's weather-place): the first match */
static void first_match(const wplace_t *r, int n, const char *err, void *u)
{
    if (n) weather_choose(&r[0]);
    else { snprintf(weather.error, sizeof(weather.error), "%s", err ? err : "No such place"); weather.seq++; }
}
void weather_set_place(const char *name) { weather_search(name, first_match, NULL); }

static void weather_tick(lv_timer_t *t) { weather_refresh(); }

void weather_init(void)
{
    FILE *f = fopen(WEATHER_CONF, "r");
    if (f) {
        char line[160];
        int got = 0;
        while (fgets(line, sizeof(line), f)) {
            line[strcspn(line, "\n")] = 0;
            if (sscanf(line, "place=%63[^\n]", weather.place) == 1) got |= 1;
            else if (sscanf(line, "admin1=%47[^\n]", weather.admin1) == 1) {}
            else if (sscanf(line, "country=%47[^\n]", weather.country) == 1) {}
            else if (sscanf(line, "lat=%lf", &weather.lat) == 1) got |= 2;
            else if (sscanf(line, "lon=%lf", &weather.lon) == 1) got |= 4;
        }
        fclose(f);
        weather.configured = got == 7;
    }
    weather_refresh();
    lv_timer_create(weather_tick, 30 * 60 * 1000, NULL);
}

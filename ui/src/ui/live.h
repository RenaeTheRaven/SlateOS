/* What the live tiles show: weather and music (the clock and the calendar
 * need only the system's time). */
#ifndef CASCADIA_UI_LIVE_H
#define CASCADIA_UI_LIVE_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <time.h>

#define WX_HOURS 24
#define WX_DAYS 7
#define WX_RESULTS 10

typedef struct {
    bool configured;            /* a place is set (/etc/cascadia-ui/weather.conf) */
    bool have;                  /* a forecast arrived */
    bool busy;
    char place[64], admin1[48], country[48];
    double lat, lon;
    /* now */
    double temp, feels, wind, precip, tmax, tmin;
    int humidity, code;         /* WMO weather code */
    bool is_day;
    /* the next 24 hours, and 7 days (from today) */
    int nhours, ndays;
    struct { char time[8]; double temp; int pop, code; } hours[WX_HOURS];
    struct { char date[12]; double tmax, tmin, rain; int pop, code; } days[WX_DAYS];
    time_t updated;
    char error[96];
    unsigned seq;               /* bumps on every change */
} weather_t;

/* a place a search found */
typedef struct {
    char name[64], admin1[48], admin2[48], country[48], cc[4], tz[48], postcode[8];
    double lat, lon;
    long population;
} wplace_t;

typedef void (*weather_cb)(bool ok, void *user);
typedef void (*search_cb)(const wplace_t *r, int n, const char *err, void *user);

#define MUSIC_MAX 64

typedef struct {
    int n;
    char path[MUSIC_MAX][160];
    char title[MUSIC_MAX][64];
    int playing;                /* index, -1 when stopped */
    unsigned seq;
} music_t;

extern weather_t weather;
extern music_t music;

void live_init(void);
/* weather.c */
void weather_init(void);
void weather_refresh(void);
void weather_fresh(weather_cb done, void *user);         /* the saved place, fetched if not recent */
int weather_fetch(weather_t *w, weather_cb done, void *user);   /* any place: w's lat and lon */
void weather_search(const char *q, search_cb done, void *user);  /* a name, a postcode, or "lat, lon" */
void weather_choose(const wplace_t *p);                    /* saved, then fetched */
void weather_place_label(const weather_t *w, char *out, size_t cap);   /* "Hobart, Tasmania, Australia" */
void weather_set_place(const char *name);                  /* the first match (ctl.c) */
const char *weather_text(int code);
uint32_t weather_color(int code);

void music_scan(void);
void music_play(int i);
void music_stop(void);

#endif

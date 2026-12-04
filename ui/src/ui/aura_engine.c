/*
 * AURA's local command engine (aura.h).  Everything here is done on the
 * iPad, offline, by Slate OS's own functions -- no shell, no programs:
 *
 *   open / launch / start APP       any app by its name ("the store", "wi-fi" ...)
 *   brightness up | down | N%       volume up | down | N% | mute
 *   battery                         time, date
 *   what is 12 times 7              + - x / and "percent of", in words or digits
 *   set a timer for 5 minutes       timers: "cancel the timers"
 *   set an alarm for 7:30 am        alarms (they need the clock set): "cancel the alarms"
 *   weather                         needs the internet (offline: says so)
 *   the terminal, the password, developer settings: the administrator
 *
 * Anything else goes to the configured language model (aura.h, providers),
 * when there is one and the internet is there; else AURA says it cannot.
 */
#include "ui/aura.h"

#include "app.h"
#include "sys/admin.h"
#include "sys/proc.h"
#include "ui/apps.h"
#include "ui/live.h"
#include "ui/stats.h"
#include "ui/ui.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <stdint.h>
#include <strings.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define ALARMS "/etc/cascadia-ui/alarms.conf"
#define CONF "/etc/slate/aura.conf"

/* ------------------------------------------------------------- words --- */

#define MAXT 48
typedef struct { char w[MAXT][24]; double num[MAXT]; bool isnum[MAXT]; int n; } toks_t;

static int small_num(const char *w)
{
    static const char *const ones[] = {"zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten",
                                       "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen", "seventeen",
                                       "eighteen", "nineteen"};
    static const char *const tens[] = {"twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"};
    for (int i = 0; i < 20; i++) if (!strcmp(w, ones[i])) return i;
    for (int i = 0; i < 8; i++) if (!strcmp(w, tens[i])) return 20 + i * 10;
    return -1;
}

/* lower case, punctuation out (but : . % kept in numbers), number words
 * joined into numbers ("twenty five" -> 25, "two hundred" -> 200) */
static void tokenize(const char *in, toks_t *t)
{
    char buf[512];
    size_t o = 0;
    for (const char *p = in; *p && o < sizeof(buf) - 2; p++) {
        char c = (char)tolower((unsigned char)*p);
        if (isalnum((unsigned char)c) || c == '\'' || c == ':' || c == '%' || (c == '.' && isdigit((unsigned char)p[1]))) buf[o++] = c;
        else if (c == '+' || c == '*' || c == '/' || c == '-' || c == '(' || c == ')') { buf[o++] = ' '; buf[o++] = c; buf[o++] = ' '; }
        else buf[o++] = ' ';
        if (o >= sizeof(buf) - 4) break;
    }
    buf[o] = 0;
    t->n = 0;
    double acc = 0, cur = 0;
    bool in_num = false;
    for (char *w = strtok(buf, " "); w && t->n < MAXT - 1; w = strtok(NULL, " ")) {
        /* 50% -> 50 percent */
        size_t l = strlen(w);
        bool pct = l > 1 && w[l - 1] == '%';
        if (pct) w[l - 1] = 0;
        char *end;
        double v = strtod(w, &end);
        int s = small_num(w);
        bool digits = *w && *end == 0 && strchr(w, ':') == NULL;
        if (s >= 0 || digits || (in_num && (!strcmp(w, "hundred") || !strcmp(w, "thousand")))) {
            if (digits) { if (in_num) { acc += cur; cur = 0; } cur = v; }
            else if (!strcmp(w, "hundred")) cur = (cur ? cur : 1) * 100;
            else if (!strcmp(w, "thousand")) { acc += (cur ? cur : 1) * 1000; cur = 0; }
            else cur += s;
            in_num = true;
            if (!digits && s < 0) {} /* hundred/thousand */
            if (pct || digits) {
                /* a number in digits stands alone */
                snprintf(t->w[t->n], sizeof(t->w[0]), "#");
                t->num[t->n] = acc + cur;
                t->isnum[t->n++] = true;
                acc = cur = 0;
                in_num = false;
                if (pct) { snprintf(t->w[t->n], sizeof(t->w[0]), "percent"); t->isnum[t->n++] = false; }
            }
            continue;
        }
        if (in_num) {
            snprintf(t->w[t->n], sizeof(t->w[0]), "#");
            t->num[t->n] = acc + cur;
            t->isnum[t->n++] = true;
            acc = cur = 0;
            in_num = false;
            if (t->n >= MAXT - 1) break;
        }
        snprintf(t->w[t->n], sizeof(t->w[0]), "%s", w);
        t->isnum[t->n++] = false;
    }
    if (in_num && t->n < MAXT) {
        snprintf(t->w[t->n], sizeof(t->w[0]), "#");
        t->num[t->n] = acc + cur;
        t->isnum[t->n++] = true;
    }
}

static int find(const toks_t *t, const char *w)
{
    for (int i = 0; i < t->n; i++) if (!t->isnum[i] && !strcmp(t->w[i], w)) return i;
    return -1;
}
static bool has(const toks_t *t, const char *w) { return find(t, w) >= 0; }

static bool first_num(const toks_t *t, int from, double *v)
{
    for (int i = from; i < t->n; i++) if (t->isnum[i]) { *v = t->num[i]; return true; }
    return false;
}

/* -------------------------------------------------------------- sums --- */

/* + - * / and ( ) over the tokens from i: a little recursive descent */
static const toks_t *E;
static int ep;
static bool ebad, ediv0;

static const char *op_at(int i)
{
    if (i >= E->n || E->isnum[i]) return NULL;
    const char *w = E->w[i];
    if (!strcmp(w, "+") || !strcmp(w, "plus") || !strcmp(w, "add")) return "+";
    if (!strcmp(w, "-") || !strcmp(w, "minus") || !strcmp(w, "subtract")) return "-";
    if (!strcmp(w, "*") || !strcmp(w, "x") || !strcmp(w, "times") || !strcmp(w, "multiplied")) return "*";
    if (!strcmp(w, "/") || !strcmp(w, "divided") || !strcmp(w, "over")) return "/";
    return NULL;
}

static void skip_by(void) { if (ep < E->n && !E->isnum[ep] && !strcmp(E->w[ep], "by")) ep++; }

static double expr(void);

static double atom(void)
{
    if (ep < E->n && !E->isnum[ep] && !strcmp(E->w[ep], "(")) {
        ep++;
        double v = expr();
        if (ep < E->n && !strcmp(E->w[ep], ")")) ep++;
        else ebad = true;
        return v;
    }
    if (ep < E->n && !E->isnum[ep] && !strcmp(E->w[ep], "-")) { ep++; return -atom(); }
    if (ep < E->n && E->isnum[ep]) {
        double v = E->num[ep++];
        /* N percent of M */
        if (ep + 1 < E->n && !strcmp(E->w[ep], "percent") && !strcmp(E->w[ep + 1], "of")) { ep += 2; return v / 100 * atom(); }
        if (ep < E->n && !strcmp(E->w[ep], "percent")) { ep++; return v / 100; }
        if (ep < E->n && !strcmp(E->w[ep], "squared")) { ep++; return v * v; }
        return v;
    }
    ebad = true;
    return 0;
}

static double term(void)
{
    double v = atom();
    const char *o;
    while (!ebad && (o = op_at(ep)) && (*o == '*' || *o == '/')) {
        ep++;
        skip_by();
        double r = atom();
        if (*o == '*') v *= r;
        else if (r == 0) { ediv0 = true; ebad = true; return 0; }
        else v /= r;
    }
    return v;
}

static double expr(void)
{
    double v = term();
    const char *o;
    while (!ebad && (o = op_at(ep)) && (*o == '+' || *o == '-')) {
        ep++;
        double r = term();
        v = *o == '+' ? v + r : v - r;
    }
    return v;
}

static bool calc(const toks_t *t, char *out, int len)
{
    /* where the sum starts: after "what is", "calculate", ... or at its first number */
    int s = 0;
    while (s < t->n && !t->isnum[s] && strcmp(t->w[s], "(") && strcmp(t->w[s], "-")) s++;
    E = t;
    ep = s;
    ebad = ediv0 = false;
    double v = expr();
    /* the whole of the rest, and at least one operation */
    while (ep < t->n && !t->isnum[ep] && (!strcmp(t->w[ep], "please") || !strcmp(t->w[ep], "equals"))) ep++;
    int ops = 0;
    for (int i = s; i < t->n; i++) {
        E = t;
        if (op_at(i) || (!t->isnum[i] && !strcmp(t->w[i], "percent")) || (!t->isnum[i] && !strcmp(t->w[i], "squared"))) ops++;
    }
    if (ediv0 && ops) { snprintf(out, len, "I can't divide by zero."); return true; }
    if (ebad || ep != t->n || !ops || s >= t->n) return false;
    if (!isfinite(v)) { snprintf(out, len, "That doesn't come to a number."); return true; }
    if (fabs(v - round(v)) < 1e-9 && fabs(v) < 1e15) snprintf(out, len, "That's %.0f.", v);
    else snprintf(out, len, "That's %.6g.", v);
    return true;
}

/* ------------------------------------------------------ timers, alarms --- */

#define MAX_TIMERS 8
static struct { uint64_t end_us; long secs; } timers[MAX_TIMERS];
static struct { int hh, mm; int fired_yday; } alarms[MAX_TIMERS];
static int nalarms;

static void dur_text(long s, char *out, int len)
{
    long h = s / 3600, m = s % 3600 / 60, ss = s % 60;
    char b[3][24] = {"", "", ""};
    if (h) snprintf(b[0], 24, "%ld hour%s", h, h == 1 ? "" : "s");
    if (m) snprintf(b[1], 24, "%ld minute%s", m, m == 1 ? "" : "s");
    if (ss) snprintf(b[2], 24, "%ld second%s", ss, ss == 1 ? "" : "s");
    snprintf(out, len, "%s%s%s%s%s", b[0], b[0][0] && (b[1][0] || b[2][0]) ? " " : "", b[1], b[1][0] && b[2][0] ? " " : "", b[2]);
}

static void ring(const char *title, const char *text)
{
    ui_notify("clock", title, text);
    ui_toast(text);
    sound_play_chime();
    printf("aura: %s: %s\n", title, text);
}

static bool clock_set(void)
{
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    return tm.tm_year >= 124;   /* 2024 or later: NTP or the build machine set it */
}

static void save_alarms(void)
{
    mkdir("/etc/cascadia-ui", 0755);
    FILE *f = fopen(ALARMS ".new", "w");
    if (!f) return;
    fprintf(f, "# AURA's alarms: HH:MM, one a line\n");
    for (int i = 0; i < nalarms; i++) fprintf(f, "%02d:%02d\n", alarms[i].hh, alarms[i].mm);
    if (fclose(f) == 0) rename(ALARMS ".new", ALARMS);
}

static void tick(lv_timer_t *lt)
{
    uint64_t now = app_now_us();
    for (int i = 0; i < MAX_TIMERS; i++)
        if (timers[i].end_us && now >= timers[i].end_us) {
            char d[64], m[96];
            dur_text(timers[i].secs, d, sizeof(d));
            snprintf(m, sizeof(m), "Your %s timer is done", d);
            timers[i].end_us = 0;
            ring("Timer", m);
        }
    if (!nalarms || !clock_set()) return;
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    for (int i = 0; i < nalarms; i++)
        if (alarms[i].hh == tm.tm_hour && alarms[i].mm == tm.tm_min && alarms[i].fired_yday != tm.tm_yday) {
            alarms[i].fired_yday = tm.tm_yday;
            char m[64];
            snprintf(m, sizeof(m), "Alarm: %02d:%02d", alarms[i].hh, alarms[i].mm);
            ring("Alarm", m);
            /* one-off: it goes once it has rung */
            alarms[i] = alarms[--nalarms];
            save_alarms();
            i--;
        }
}

static bool timer_req(const toks_t *t, char *out, int len)
{
    if (!has(t, "timer") && !has(t, "timers") && !has(t, "countdown")) return false;
    if (has(t, "cancel") || has(t, "stop") || has(t, "clear") || has(t, "delete")) {
        int n = 0;
        for (int i = 0; i < MAX_TIMERS; i++) if (timers[i].end_us) { timers[i].end_us = 0; n++; }
        snprintf(out, len, n ? "Cancelled %d timer%s." : "There are no timers running.", n, n == 1 ? "" : "s");
        return true;
    }
    long secs = 0;
    for (int i = 0; i < t->n; i++) {
        double v = 0;
        if (t->isnum[i]) v = t->num[i];
        else if ((!strcmp(t->w[i], "a") || !strcmp(t->w[i], "an")) && i + 1 < t->n) v = 1;
        else if (!strcmp(t->w[i], "half") && i + 2 < t->n && (!strcmp(t->w[i + 1], "an") || !strcmp(t->w[i + 1], "a"))) { v = 0.5; i++; }
        else continue;
        if (i + 1 >= t->n) break;
        const char *u = t->w[i + 1];
        if (!strncmp(u, "second", 6) || !strncmp(u, "sec", 3)) secs += (long)v;
        else if (!strncmp(u, "minute", 6) || !strncmp(u, "min", 3)) secs += (long)(v * 60);
        else if (!strncmp(u, "hour", 4)) secs += (long)(v * 3600);
    }
    if (secs <= 0 || secs > 24 * 3600) {
        /* "what timers" */
        int n = 0;
        char b[200] = "";
        for (int i = 0; i < MAX_TIMERS; i++)
            if (timers[i].end_us) {
                char d[48];
                dur_text((long)((timers[i].end_us - app_now_us()) / 1000000) + 1, d, sizeof(d));
                if (n) strncat(b, ", ", sizeof(b) - strlen(b) - 1);
                strncat(b, d, sizeof(b) - strlen(b) - 1);
                n++;
            }
        if (n) snprintf(out, len, "Left on your timer%s: %s.", n == 1 ? "" : "s", b);
        else snprintf(out, len, "How long? Say, \"set a timer for 5 minutes\".");
        return true;
    }
    for (int i = 0; i < MAX_TIMERS; i++)
        if (!timers[i].end_us) {
            timers[i].end_us = app_now_us() + (uint64_t)secs * 1000000u;
            timers[i].secs = secs;
            char d[64];
            dur_text(secs, d, sizeof(d));
            snprintf(out, len, "Timer set for %s.", d);
            return true;
        }
    snprintf(out, len, "There are already %d timers running.", MAX_TIMERS);
    return true;
}

static bool alarm_req(const toks_t *t, const char *raw, char *out, int len)
{
    bool wake = has(t, "wake");
    if (!has(t, "alarm") && !has(t, "alarms") && !wake) return false;
    if (has(t, "cancel") || has(t, "stop") || has(t, "clear") || has(t, "delete") || has(t, "remove")) {
        int n = nalarms;
        nalarms = 0;
        save_alarms();
        snprintf(out, len, n ? "Cancelled %d alarm%s." : "There are no alarms set.", n, n == 1 ? "" : "s");
        return true;
    }
    /* the time: 7:30, 7 30, 7, then am / pm / morning / evening / tonight */
    int hh = -1, mm = 0;
    const char *colon = strchr(raw, ':');
    if (colon && colon > raw && isdigit((unsigned char)colon[-1]) && isdigit((unsigned char)colon[1])) {
        const char *b = colon;
        while (b > raw && isdigit((unsigned char)b[-1])) b--;
        hh = atoi(b);
        mm = atoi(colon + 1);
    } else {
        for (int i = 0; i < t->n; i++)
            if (t->isnum[i]) {
                hh = (int)t->num[i];
                if (i + 1 < t->n && t->isnum[i + 1]) mm = (int)t->num[i + 1];
                else if (hh >= 100) { mm = hh % 100; hh /= 100; }   /* 730 */
                break;
            }
    }
    bool pm = has(t, "pm") || has(t, "p") || has(t, "evening") || has(t, "tonight") || has(t, "afternoon");
    bool am = has(t, "am") || has(t, "a.m") || has(t, "morning");
    if (hh < 0) {
        if (!nalarms) snprintf(out, len, "What time? Say, \"set an alarm for 7:30 am\".");
        else {
            char b[160] = "";
            for (int i = 0; i < nalarms; i++) {
                char x[12];
                snprintf(x, sizeof(x), "%s%02d:%02d", i ? ", " : "", alarms[i].hh, alarms[i].mm);
                strncat(b, x, sizeof(b) - strlen(b) - 1);
            }
            snprintf(out, len, "Your alarms: %s.", b);
        }
        return true;
    }
    if (pm && hh < 12) hh += 12;
    if (am && hh == 12) hh = 0;
    if (hh > 23 || mm > 59) { snprintf(out, len, "That isn't a time I know."); return true; }
    if (!clock_set()) { snprintf(out, len, "The clock isn't set yet, so an alarm can't ring on time. Join Wi-Fi and try again."); return true; }
    if (nalarms >= MAX_TIMERS) { snprintf(out, len, "There are already %d alarms set.", MAX_TIMERS); return true; }
    alarms[nalarms].hh = hh;
    alarms[nalarms].mm = mm;
    alarms[nalarms++].fired_yday = -1;
    save_alarms();
    int h12 = hh % 12 ? hh % 12 : 12;
    snprintf(out, len, "Alarm set for %d:%02d %s. It rings while Slate OS is running.", h12, mm, hh < 12 ? "am" : "pm");
    return true;
}

static void load_alarms(void)
{
    FILE *f = fopen(ALARMS, "r");
    if (!f) return;
    char line[32];
    while (nalarms < MAX_TIMERS && fgets(line, sizeof(line), f)) {
        int h, m;
        if (sscanf(line, "%d:%d", &h, &m) == 2 && h >= 0 && h < 24 && m >= 0 && m < 60) {
            alarms[nalarms].hh = h;
            alarms[nalarms].mm = m;
            alarms[nalarms++].fired_yday = -1;
        }
    }
    fclose(f);
}

/* ---------------------------------------------------------- the rest --- */

/* the internet, not just a route: a default route, and a TCP connection to
 * a well-known resolver within a second (the USB cable's route to the
 * build machine is there whether or not it shares a connection) */
static bool reach(const char *ip, int port, int ms)
{
    int s = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (s < 0) return false;
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)port);
    inet_pton(AF_INET, ip, &a.sin_addr);
    bool ok = connect(s, (struct sockaddr *)&a, sizeof(a)) == 0;
    if (!ok && errno == EINPROGRESS) {
        struct pollfd p = {s, POLLOUT, 0};
        int err = 0;
        socklen_t el = sizeof(err);
        ok = poll(&p, 1, ms) == 1 && getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &el) == 0 && err == 0;
    }
    close(s);
    return ok;
}

bool aura_online(void)
{
    FILE *f = fopen("/proc/net/route", "r");
    if (!f) return false;
    char line[256];
    bool route = false;
    while (!route && fgets(line, sizeof(line), f)) {
        char ifn[32];
        unsigned dest;
        if (sscanf(line, "%31s %x", ifn, &dest) == 2 && dest == 0 && strcmp(ifn, "lo")) route = true;
    }
    fclose(f);
    return route && (reach("1.1.1.1", 443, 700) || reach("8.8.8.8", 53, 500));
}

static bool set_level(const toks_t *t, bool brightness, char *out, int len)
{
    int cur = -1, max = 100;
    if (brightness) {
        if (!app.backlight.present) { snprintf(out, len, "There is no backlight I can set."); return true; }
        max = app.backlight.max;
        cur = sys_backlight_get(&app.backlight) * 100 / (max ? max : 1);
    } else {
        cur = sound_volume_get();
        if (cur < 0) { snprintf(out, len, "I can't reach the sound mixer."); return true; }
    }
    double v;
    int want = cur;
    if (first_num(t, 0, &v)) want = (int)v;
    else if (has(t, "up") || has(t, "louder") || has(t, "brighter") || has(t, "increase") || has(t, "raise")) want = cur + 15;
    else if (has(t, "down") || has(t, "quieter") || has(t, "dimmer") || has(t, "darker") || has(t, "decrease") || has(t, "lower")) want = cur - 15;
    else if (has(t, "max") || has(t, "maximum") || has(t, "full")) want = 100;
    else if (!brightness && (has(t, "mute") || has(t, "off"))) want = 0;
    else { snprintf(out, len, "%s is at %d%%.", brightness ? "Brightness" : "The volume", cur); return true; }
    want = want < (brightness ? 5 : 0) ? (brightness ? 5 : 0) : want > 100 ? 100 : want;
    if (brightness) sys_backlight_set(&app.backlight, want * max / 100);
    else sound_volume_set(want);
    snprintf(out, len, "%s set to %d%%.", brightness ? "Brightness" : "Volume", want);
    return true;
}

/* an app by (a part of) its name, after open / launch / start / show */
static capp_t *find_app(const char *rest)
{
    static const struct { const char *say, *id; } alias[] = {
        {"store", "store"}, {"app store", "store"}, {"wifi", "wifi"}, {"wi fi", "wifi"}, {"wireless", "wifi"},
        {"pictures", "photos"}, {"gallery", "photos"}, {"calculator", "calculator"}, {"timer", "clock"},
        {"games", "games"}, {"settings", "settings"}, {"music", "music"},
    };
    for (unsigned i = 0; i < sizeof(alias) / sizeof(alias[0]); i++)
        if (strstr(rest, alias[i].say)) { capp_t *a = apps_find(alias[i].id); if (a) return a; }
    capp_t *best = NULL;
    size_t bl = 0;
    for (int i = 0; i < apps_count(); i++) {
        capp_t *a = apps_get(i);
        char n[64];
        size_t l = 0;
        for (const char *p = a->name; *p && l < sizeof(n) - 1; p++)
            if (isalnum((unsigned char)*p) || *p == ' ') n[l++] = (char)tolower((unsigned char)*p);
        n[l] = 0;
        if (l && strstr(rest, n) && l > bl) { best = a; bl = l; }
    }
    return best;
}

static capp_t *launch_me;
static void do_launch(lv_timer_t *t) { if (launch_me) apps_launch(launch_me); launch_me = NULL; }

static void after_admin(void *u)
{
    capp_t *a = u;
    if (a) apps_launch(a);
    else ui_show_settings();
}
static capp_t *admin_app;
static const char *admin_why;
static void ask_admin(lv_timer_t *t) { admin_require(admin_why, after_admin, admin_app); }

/* the administrator, after AURA has said so: the same prompt as anywhere */
static void need_admin(const char *why, capp_t *then, aura_result_t *r)
{
    r->kind = AURA_ADMIN;
    snprintf(r->reply, sizeof(r->reply), "%s needs the administrator. Enter the password to go on.", why);
    admin_why = why;
    admin_app = then;
    lv_timer_t *t = lv_timer_create(ask_admin, 1200, NULL);
    lv_timer_set_repeat_count(t, 1);
}

/* ----------------------------------------------------------- the model --- */

static aura_reply_cb pending_cb;
static void llm_done_kind(const aura_result_t *in, aura_reply_cb cb);

static void llm_done(const char *reply, void *u)
{
    if (reply && !strncmp(reply, "say\t", 4)) reply += 4;
    aura_result_t r = {(aura_kind_t)(intptr_t)u, ""};
    if (reply && *reply) {
        /* no markdown on the screen or in the voice */
        /* and typography the screen's font lacks, as plain ASCII:
         * ' ' " " - - - ... and the spaces that do not break */
        static const struct { const char *u, *a; } typo[] = {
            {"\xe2\x80\x98", "'"}, {"\xe2\x80\x99", "'"}, {"\xe2\x80\x9c", "\""}, {"\xe2\x80\x9d", "\""},
            {"\xe2\x80\x90", "-"}, {"\xe2\x80\x91", "-"}, {"\xe2\x80\x92", "-"}, {"\xe2\x80\x93", "-"},
            {"\xe2\x80\x94", " - "}, {"\xe2\x80\xa6", "..."}, {" h\xe2\x81\xbb\xc2\xb9", "/h"}, {"\xe2\x81\xbb\xc2\xb9", ""},
            {"\xc2\xb0" "C", " degrees"}, {"\xc2\xb0", " degrees"}, {"\xe2\x80\xaf%", "%"}, {"\xc2\xa0", " "}, {"\xe2\x80\xaf", " "}, {"\xe2\x80\x89", " "},
        };
        size_t o = 0;
        for (const char *p = reply; *p && o < sizeof(r.reply) - 4; p++) {
            bool done = false;
            for (unsigned k = 0; k < sizeof(typo) / sizeof(typo[0]) && !done; k++) {
                size_t l = strlen(typo[k].u);
                if (!strncmp(p, typo[k].u, l)) {
                    for (const char *a = typo[k].a; *a && o < sizeof(r.reply) - 4; a++)
                        if (!(*a == ' ' && o && r.reply[o - 1] == ' ')) r.reply[o++] = *a;
                    p += l - 1;
                    done = true;
                }
            }
            if (done) continue;
            char ch = *p == '\n' ? ' ' : *p;
            if (ch == ' ' && o && r.reply[o - 1] == ' ') continue;
            if (ch != '*' && ch != '#' && ch != '`' && ch != '_') r.reply[o++] = ch;
        }
        r.reply[o] = 0;
    }
    else { r.kind = AURA_UNKNOWN; snprintf(r.reply, sizeof(r.reply), "I couldn't get an answer just now. Try again in a moment."); }
    if (pending_cb) pending_cb(&r);
    pending_cb = NULL;
}

static bool agent_ready(void);
static void agent_start(const char *text, aura_reply_cb cb);
static void local_weather(aura_reply_cb cb);

static bool weather_intent(const toks_t *t)
{
    static const char *const w[] = {"weather", "rain", "raining", "forecast", "temperature", "umbrella", "hot", "cold",
                                    "sunny", "storm", "storms", "wind", "windy", "humid", "humidity", "degrees", "showers"};
    for (unsigned i = 0; i < sizeof(w) / sizeof(w[0]); i++) if (has(t, w[i])) return true;
    return false;
}

/* a short, plain command the local engine does itself, at once -- the rest
 * (conversation, anything ambiguous) goes to GPT-OSS when it is there */
static bool plain_command(const toks_t *t)
{
    if (t->n > 7) return false;
    static const char *const k[] = {"open", "launch", "start", "timer", "alarm", "alarms", "timers", "brightness", "brighter",
                                    "dimmer", "volume", "louder", "quieter", "mute", "unmute", "battery", "time", "date",
                                    "plus", "minus", "times", "divided", "+", "-", "*", "/", "percent", "hello", "hi",
                                    "thanks", "thank", "help"};
    for (unsigned i = 0; i < sizeof(k) / sizeof(k[0]); i++) if (has(t, k[i])) return true;
    return false;
}

/* an answer from outside (GPT-OSS, a fetch): cleaned for the screen and
 * the voice, then delivered */
static void llm_done_kind(const aura_result_t *in, aura_reply_cb cb)
{
    aura_reply_cb keep = pending_cb;
    pending_cb = cb;
    llm_done(in->reply[0] ? in->reply : NULL, (void *)(intptr_t)in->kind);
    pending_cb = keep;
}

void aura_request(const char *text, aura_reply_cb cb)
{
    aura_result_t r = {AURA_DONE, ""};
    toks_t t;
    tokenize(text, &t);
    /* conversation, ambiguity, the weather: GPT-OSS with AURA's functions --
     * but never past the two refusals below, which come first either way */
    bool refuse = has(&t, "sudo") || has(&t, "shell") || has(&t, "execute") || has(&t, "rm") ||
                  (has(&t, "run") && has(&t, "command")) || has(&t, "terminal") || has(&t, "console");
    if (!refuse && agent_ready() && (weather_intent(&t) || !plain_command(&t))) {
        printf("aura: \"%s\" -> GPT-OSS\n", text);
        agent_start(text, cb);
        return;
    }
    char raw[256];
    snprintf(raw, sizeof(raw), "%s", text);
    for (char *p = raw; *p; p++) *p = (char)tolower((unsigned char)*p);
    printf("aura: \"%s\"\n", text);

    /* never a shell, whatever is asked */
    if (has(&t, "sudo") || has(&t, "shell") || has(&t, "execute") || has(&t, "rm") || (has(&t, "run") && has(&t, "command"))) {
        snprintf(r.reply, sizeof(r.reply), "I don't run commands. Slate OS keeps that to the administrator, in Terminal.");
        r.kind = AURA_UNKNOWN;
    } else if (has(&t, "terminal") || has(&t, "console")) {
        need_admin("Terminal", apps_find("terminal"), &r);
    } else if ((has(&t, "password") || has(&t, "administrator") || has(&t, "developer") || has(&t, "security")) &&
               !has(&t, "what")) {
        need_admin("Security settings", NULL, &r);
    } else if (timer_req(&t, r.reply, sizeof(r.reply))) {
    } else if (alarm_req(&t, raw, r.reply, sizeof(r.reply))) {
    } else if (has(&t, "brightness") || has(&t, "brighter") || has(&t, "dimmer") || has(&t, "screen")) {
        set_level(&t, true, r.reply, sizeof(r.reply));
    } else if (has(&t, "volume") || has(&t, "louder") || has(&t, "quieter") || has(&t, "mute") || has(&t, "unmute")) {
        if (has(&t, "unmute")) { sound_volume_set(60); snprintf(r.reply, sizeof(r.reply), "Volume set to 60%%."); }
        else set_level(&t, false, r.reply, sizeof(r.reply));
    } else if (has(&t, "battery") || has(&t, "charge") || has(&t, "charging")) {
        const sys_battery_t *b = &stats.bat;
        if (!b->present) snprintf(r.reply, sizeof(r.reply), "I can't read the battery.");
        else snprintf(r.reply, sizeof(r.reply), "The battery is at %d%%%s.", b->capacity,
                      b->charger_online ? ", and charging" : "");
    } else if ((has(&t, "time") && !has(&t, "timer")) || has(&t, "date") || has(&t, "day") || has(&t, "today")) {
        if (!clock_set()) snprintf(r.reply, sizeof(r.reply), "The clock isn't set yet: join Wi-Fi and it sets itself.");
        else {
            time_t now = time(NULL);
            struct tm tm;
            localtime_r(&now, &tm);
            int h12 = tm.tm_hour % 12 ? tm.tm_hour % 12 : 12;
            static const char *const days[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
            static const char *const months[] = {"January", "February", "March", "April", "May", "June", "July",
                                                 "August", "September", "October", "November", "December"};
            if (has(&t, "time")) snprintf(r.reply, sizeof(r.reply), "It's %d:%02d %s.", h12, tm.tm_min, tm.tm_hour < 12 ? "am" : "pm");
            else snprintf(r.reply, sizeof(r.reply), "It's %s, %d %s.", days[tm.tm_wday], tm.tm_mday, months[tm.tm_mon]);
        }
    } else if (has(&t, "weather") || has(&t, "temperature") || has(&t, "rain") || has(&t, "forecast")) {
        if (!aura_online()) { r.kind = AURA_OFFLINE; snprintf(r.reply, sizeof(r.reply), "The weather needs the internet, and I'm offline."); }
        else if (!weather.configured) snprintf(r.reply, sizeof(r.reply), "Which town are you in? Set it in the Weather app and I'll know.");
        else { local_weather(cb); return; }
    } else if (find(&t, "open") == 0 || find(&t, "launch") == 0 || find(&t, "start") == 0 || find(&t, "show") == 0 ||
               has(&t, "open") || has(&t, "launch")) {
        char rest[256] = "";
        int from = find(&t, "open") >= 0 ? find(&t, "open") : find(&t, "launch") >= 0 ? find(&t, "launch") : 0;
        for (int i = from + 1; i < t.n; i++) {
            if (t.isnum[i]) continue;
            strncat(rest, t.w[i], sizeof(rest) - strlen(rest) - 2);
            strcat(rest, " ");
        }
        capp_t *a = find_app(rest);
        if (!a) snprintf(r.reply, sizeof(r.reply), "I couldn't find an app called \"%s\".", rest[0] ? rest : "that");
        else if (!strcmp(a->id, "terminal")) need_admin("Terminal", a, &r);
        else if (!strcmp(a->id, "aura")) snprintf(r.reply, sizeof(r.reply), "I'm already here.");
        else {
            snprintf(r.reply, sizeof(r.reply), "Opening %s.", a->name);
            launch_me = a;
            lv_timer_t *lt = lv_timer_create(do_launch, 900, NULL);
            lv_timer_set_repeat_count(lt, 1);
        }
    } else if (calc(&t, r.reply, sizeof(r.reply))) {
    } else if (has(&t, "hello") || has(&t, "hi") || has(&t, "hey")) {
        snprintf(r.reply, sizeof(r.reply), "Hello. What can I do for you?");
    } else if (has(&t, "thanks") || has(&t, "thank")) {
        snprintf(r.reply, sizeof(r.reply), "You're welcome.");
    } else if (has(&t, "who") && has(&t, "you")) {
        snprintf(r.reply, sizeof(r.reply), "I'm AURA, Slate OS's assistant. I run here on the iPad.");
    } else if (has(&t, "help") || (has(&t, "what") && has(&t, "can") && has(&t, "do"))) {
        snprintf(r.reply, sizeof(r.reply), "Open apps, set brightness and volume, tell you the battery and the time, do sums, "
                                           "and set timers and alarms. Try \"set a timer for 10 minutes\".");
    } else if (agent_ready()) {
        printf("aura: \"%s\" -> GPT-OSS (no local command)\n", text);
        agent_start(text, cb);
        return;
    } else if (aura_llm()) {
        if (!aura_online()) { r.kind = AURA_OFFLINE; snprintf(r.reply, sizeof(r.reply), "I need the internet for that, and I'm offline."); }
        else if (aura_llm()->ask(text, llm_done, NULL) == 0) {
            pending_cb = cb;
            r.kind = AURA_PENDING;
            snprintf(r.reply, sizeof(r.reply), "Let me think.");
        } else { r.kind = AURA_UNKNOWN; snprintf(r.reply, sizeof(r.reply), "I couldn't reach %s.", aura_llm()->name); }
    } else {
        r.kind = AURA_UNKNOWN;
        snprintf(r.reply, sizeof(r.reply), "I can't do that yet. Try \"open settings\", \"battery\" or \"what is 12 times 7\".");
    }
    cb(&r);
}

/* ------------------------------------------------------------ grammar --- */

int aura_write_grammar(const char *path)
{
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "#JSGF V1.0;\ngrammar aura;\n"
               "public <request> = <open> | <level> | <sum> | <timer> | <alarm> | <info> | <talk>;\n"
               "<n1> = one | two | three | four | five | six | seven | eight | nine | ten | eleven | twelve | thirteen "
               "| fourteen | fifteen | sixteen | seventeen | eighteen | nineteen;\n"
               "<n10> = twenty | thirty | forty | fifty | sixty | seventy | eighty | ninety;\n"
               "<num> = <n1> | <n10> [<n1>] | [<n1>] hundred [[and] (<n1> | <n10> [<n1>])] | zero;\n"
               "<open> = (open | launch | start | show) [the] <app>;\n"
               "<level> = (set [the] (brightness | volume) to <num> [percent]) | ((brightness | volume) (up | down)) "
               "| louder | quieter | brighter | dimmer | mute | unmute;\n"
               "<sum> = [what is | what's | calculate] <num> (plus | minus | times | divided by) <num>;\n"
               "<unit> = second | seconds | minute | minutes | hour | hours;\n"
               "<timer> = (set [a] timer for (<num> | a | an) <unit>) | (cancel [the] timers);\n"
               "<alarm> = (set [an] alarm for <num> [<num>] [a m | p m]) | (cancel [the] alarms);\n"
               "<info> = [how much] battery [is left] | what time is it | what is the time | what day is it "
               "| [what is the] weather | open [the] terminal;\n"
               "<talk> = hello | thank you | what can you do | who are you;\n"
               "<app> = ");
    /* the apps' names, in words the dictionary has */
    bool first = true;
    for (int i = 0; i < apps_count(); i++) {
        capp_t *a = apps_get(i);
        char n[64];
        size_t l = 0;
        for (const char *p = a->name; *p && l < sizeof(n) - 1; p++) {
            char c = (char)tolower((unsigned char)*p);
            if (isalpha((unsigned char)c) || c == ' ') n[l++] = c;
            else if (c == '-') n[l++] = ' ';
        }
        n[l] = 0;
        if (!l) continue;
        fprintf(f, "%s%s", first ? "" : " | ", n);
        first = false;
    }
    fprintf(f, "%sstore | wi fi | pictures;\n", first ? "" : " | ");
    return fclose(f);
}

/* ---------------------------------------------------------- providers --- */

static char conf_llm[24], conf_tts[24], ollama_url[200], ollama_model[64];

static void load_conf(void)
{
    FILE *f = fopen(CONF, "r");
    conf_llm[0] = conf_tts[0] = ollama_url[0] = ollama_model[0] = 0;
    if (!f) return;
    char line[300];
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\n")] = 0;
        sscanf(line, "llm=%23s", conf_llm);
        sscanf(line, "tts=%23s", conf_tts);
        sscanf(line, "ollama_url=%199s", ollama_url);
        sscanf(line, "ollama_model=%63s", ollama_model);
    }
    fclose(f);
}

/* Ollama (/api/generate, stream off): the prompt in a JSON file, wget as
 * slate, the "response" field out of the answer */
static aura_text_cb oll_cb;
static void *oll_user;

static void json_str(FILE *f, const char *s)
{
    fputc('"', f);
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') fprintf(f, "\\%c", *s);
        else if ((unsigned char)*s < 0x20) fprintf(f, "\\u%04x", *s);
        else fputc(*s, f);
    }
    fputc('"', f);
}

static void oll_done(int status, const char *out, void *u)
{
    char reply[320] = "";
    const char *p = status == 0 ? strstr(out, "\"response\":\"") : NULL;
    if (p) {
        p += 12;
        size_t o = 0;
        for (; *p && *p != '"' && o < sizeof(reply) - 1; p++) {
            if (*p == '\\' && p[1]) {
                p++;
                reply[o++] = *p == 'n' ? ' ' : *p == 't' ? ' ' : *p == 'u' ? '?' : *p;
                if (*p == 'u') p += 4;
            } else reply[o++] = *p;
        }
        reply[o] = 0;
    }
    if (oll_cb) oll_cb(p ? reply : NULL, oll_user);
}

static bool oll_configured(void)
{
    return !strcmp(conf_llm, "ollama") && !strncmp(ollama_url, "http", 4) && ollama_model[0] &&
           strspn(ollama_url, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:/._-") == strlen(ollama_url) &&
           strspn(ollama_model, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:._-") == strlen(ollama_model);
}

static int oll_ask(const char *prompt, aura_text_cb done, void *user)
{
    proc_cred_t c;
    if (!proc_app_cred(&c)) return -1;
    mkdir("/run/aura", 0755);
    FILE *f = fopen("/run/aura/ollama.json", "w");
    if (!f) return -1;
    char sys[] = "You are AURA, the assistant on a Slate OS tablet. Answer in one or two short sentences. ";
    fprintf(f, "{\"model\":");
    json_str(f, ollama_model);
    fprintf(f, ",\"stream\":false,\"prompt\":");
    char full[600];
    snprintf(full, sizeof(full), "%s%s", sys, prompt);
    json_str(f, full);
    fprintf(f, "}");
    fclose(f);
    chmod("/run/aura/ollama.json", 0644);
    oll_cb = done;
    oll_user = user;
    char cmd[400];
    snprintf(cmd, sizeof(cmd), "wget -q -T 60 -O - --header 'Content-Type: application/json' --post-file /run/aura/ollama.json '%s/api/generate'",
             ollama_url);
    return proc_run_as(cmd, &c, oll_done, NULL, NULL);
}

static const aura_llm_t ollama = {"Ollama", oll_configured, oll_ask};

/* GPT-OSS on Groq, through aura-cloud (run as the user aura, which alone
 * reads the keys): the conversation's last turns in a file, the reply on
 * its stdout.  The default once AURA has keys, unless aura.conf says llm=. */
#define CLOUD "/usr/local/bin/aura-cloud"
#define TURNS 6
static char turns[TURNS][2][600];       /* [i][0] the user, [i][1] AURA */
static int nturns;
static aura_text_cb gq_cb;
static char gq_q[600];

static bool gq_configured(void)
{
    return (!conf_llm[0] || !strcmp(conf_llm, "groq")) && !access(CLOUD, X_OK) && !access("/etc/slate/aura/secrets", F_OK);
}

static void gq_done(int status, const char *out, void *u)
{
    if (status == 0 && out && *out) {
        /* kept for the next turn's context */
        if (nturns == TURNS) { memmove(turns, turns + 1, sizeof(turns[0]) * (TURNS - 1)); nturns--; }
        snprintf(turns[nturns][0], sizeof(turns[0][0]), "%s", gq_q);
        snprintf(turns[nturns][1], sizeof(turns[0][1]), "%s", out);
        nturns++;
    }
    printf("aura: GPT-OSS %s\n", status == 0 ? "answered" : status == 4 ? "refused (key or quota)" : "unreachable");
    if (gq_cb) gq_cb(status == 0 ? out : NULL, NULL);
}

static void one_line(FILE *f, const char *role, const char *t)
{
    fprintf(f, "%s\t", role);
    for (; *t; t++) fputc(*t == '\n' || *t == '\t' ? ' ' : *t, f);
    fputc('\n', f);
}

static int gq_ask(const char *prompt, aura_text_cb done, void *user)
{
    proc_cred_t c;
    if (!proc_aura_cred(&c)) return -1;
    mkdir("/run/aura", 0755);
    FILE *f = fopen("/run/aura/conversation.new", "w");
    if (!f) return -1;
    /* the last few turns, then this one: a conversation, not one-offs */
    for (int i = nturns > 3 ? nturns - 3 : 0; i < nturns; i++) { one_line(f, "user", turns[i][0]); one_line(f, "assistant", turns[i][1]); }
    one_line(f, "user", prompt);
    fclose(f);
    if (chown("/run/aura/conversation.new", 0, c.gid) || chmod("/run/aura/conversation.new", 0640) ||
        rename("/run/aura/conversation.new", "/run/aura/conversation"))
        return -1;
    snprintf(gq_q, sizeof(gq_q), "%s", prompt);
    gq_cb = done;
    return proc_run_as("exec " CLOUD " ask /run/aura/conversation", &c, gq_done, user, NULL);
}

static const aura_llm_t groq = {"GPT-OSS", gq_configured, gq_ask};

/* ElevenLabs: the interface, ready -- its audio is MP3, and Slate OS has no
 * MP3 decoder on the iPad yet (docs/AURA.md), so it is not offered */
static bool el_configured(void) { return false; }
static int el_speak(const char *text, aura_audio_cb done, void *user) { (void)text; (void)done; (void)user; return -1; }
static const aura_tts_t elevenlabs = {"ElevenLabs", el_configured, el_speak};

const aura_llm_t *aura_llm(void) { return ollama.configured() ? &ollama : groq.configured() ? &groq : NULL; }
const aura_tts_t *aura_tts(void) { return !strcmp(conf_tts, "elevenlabs") && elevenlabs.configured() ? &elevenlabs : NULL; }

void aura_engine_init(void)
{
    load_conf();
    load_alarms();
    lv_timer_create(tick, 1000, NULL);
    printf("aura: %d alarm(s); language model: %s\n", nalarms, aura_llm() ? aura_llm()->name : "none");
}

/* ============================================================ the agent ===
 * GPT-OSS with AURA's functions (/usr/share/slate/aura/tools.json): it may
 * ask for them by name; each request is checked here -- its name against
 * this list, every argument by type and range -- and run by Slate OS's own
 * code.  There is no function that runs a program, and Terminal still goes
 * through the administrator's prompt.  Up to 4 rounds a request.
 */
#define TOOLS "/usr/share/slate/aura/tools.json"
#define MAX_EX 24

static char ex[MAX_EX][2400];       /* this request's calls and results, as conversation lines */
static int nex, rounds, waiting;
static bool dispatching;        /* running this round's calls: a result that comes at once must not ask again */
static char ag_text[600];
static aura_reply_cb ag_cb;
static aura_kind_t ag_kind;

/* the online check costs up to a second: kept for 30 s */
static bool online_cached(void)
{
    static uint64_t at;
    static bool last;
    uint64_t now = app_now_us();
    if (!at || now - at > 30000000ull) { last = aura_online(); at = now; }
    return last;
}

static bool agent_ready(void) { return groq.configured() && !access(TOOLS, R_OK) && online_cached(); }

/* a flat JSON object's values (the arguments are flat) */
static bool ja_str(const char *j, const char *key, char *out, size_t cap)
{
    char k[48];
    snprintf(k, sizeof(k), "\"%s\"", key);
    const char *p = strstr(j, k);
    if (!p) return false;
    p += strlen(k);
    while (*p == ' ' || *p == ':') p++;
    if (*p != '"') return false;
    p++;
    size_t o = 0;
    for (; *p && *p != '"' && o + 1 < cap; p++) {
        if (*p == '\\' && p[1]) p++;
        out[o++] = *p;
    }
    out[o] = 0;
    return true;
}

static bool ja_num(const char *j, const char *key, double *v)
{
    char k[48];
    snprintf(k, sizeof(k), "\"%s\"", key);
    const char *p = strstr(j, k);
    if (!p) return false;
    p += strlen(k);
    while (*p == ' ' || *p == ':' || *p == '"') p++;
    char *e;
    double d = strtod(p, &e);
    if (e == p || !isfinite(d)) return false;
    *v = d;
    return true;
}

static void jesc(char *out, size_t cap, const char *s)
{
    size_t o = 0;
    for (; *s && o + 3 < cap; s++) {
        if (*s == '"' || *s == '\\') out[o++] = '\\';
        out[o++] = (*s == '\n' || *s == '\t') ? ' ' : *s;
    }
    out[o] = 0;
}

static void add_ex(const char *fmt, const char *a, const char *b, const char *c)
{
    if (nex < MAX_EX) snprintf(ex[nex++], sizeof(ex[0]), fmt, a, b, c);
}

/* ------------------------------------------------------- the weather --- */


static void weather_json(const weather_t *w, char *out, size_t cap)
{
    char place[200], pe[220];
    weather_place_label(w, place, sizeof(place));
    jesc(pe, sizeof(pe), place);
    size_t o = (size_t)snprintf(out, cap,
                                "{\"place\":\"%s\",\"now\":{\"temp_c\":%.0f,\"feels_like_c\":%.0f,\"condition\":\"%s\","
                                "\"humidity\":%d,\"wind_kmh\":%.0f,\"rain_mm_now\":%.1f},\"next_hours\":[",
                                pe, w->temp, w->feels, weather_text(w->code), w->humidity, w->wind, w->precip);
    for (int i = 0; i < w->nhours && i < 24 && o + 120 < cap; i += 2)
        o += (size_t)snprintf(out + o, cap - o, "%s{\"time\":\"%s\",\"temp_c\":%.0f,\"rain_chance\":%d,\"condition\":\"%s\"}",
                              i ? "," : "", w->hours[i].time, w->hours[i].temp, w->hours[i].pop, weather_text(w->hours[i].code));
    o += (size_t)snprintf(out + o, cap - o, "],\"days\":[");
    /* each day named here (Today, Tomorrow, Saturday ...): the model does not
     * work weekdays out from dates, it gets them wrong */
    static const char *const wd[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    for (int i = 0; i < w->ndays && o + 190 < cap; i++) {
        struct tm dt = {0};
        const char *dn = "";
        if (sscanf(w->days[i].date, "%d-%d-%d", &dt.tm_year, &dt.tm_mon, &dt.tm_mday) == 3) {
            dt.tm_year -= 1900;
            dt.tm_mon -= 1;
            dt.tm_hour = 12;
            mktime(&dt);
            dn = wd[dt.tm_wday];
        }
        o += (size_t)snprintf(out + o, cap - o,
                              "%s{\"day\":\"%s%s%s\",\"date\":\"%s\",\"max_c\":%.0f,\"min_c\":%.0f,\"rain_chance\":%d,\"rain_mm\":%.1f,\"condition\":\"%s\"}",
                              i ? "," : "", i == 0 ? "Today, " : i == 1 ? "Tomorrow, " : "", dn, "", w->days[i].date,
                              w->days[i].tmax, w->days[i].tmin, w->days[i].pop, w->days[i].rain, weather_text(w->days[i].code));
    }
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    char today[16];
    strftime(today, sizeof(today), "%Y-%m-%d", &tm);
    snprintf(out + o, cap - o, "],\"local_date\":\"%s\",\"source\":\"Open-Meteo\"}", today);
}

static void agent_continue(void);

/* each get_weather its own: a place of its own, or the saved one */
typedef struct { char id[80]; weather_t w; bool saved; } wx_job_t;

static void wx_fetched(bool ok, void *u)
{
    wx_job_t *j = u;
    const weather_t *w = j->saved ? &weather : &j->w;
    static char res[2400];
    if (ok) weather_json(w, res, sizeof(res));
    else snprintf(res, sizeof(res), "{\"error\":\"the forecast could not be fetched (%s)\"}", w->error[0] ? w->error : "no connection");
    add_ex("result\t%s\t%s%s", j->id, res, "");
    free(j);
    if (--waiting == 0 && !dispatching) agent_continue();
}

static void wx_found(const wplace_t *r, int n, const char *err, void *u)
{
    wx_job_t *j = u;
    if (!n) {
        char res[200];
        snprintf(res, sizeof(res), "{\"error\":\"no place by that name was found (%s)\"}", err ? err : "none");
        add_ex("result\t%s\t%s%s", j->id, res, "");
        free(j);
        if (--waiting == 0 && !dispatching) agent_continue();
        return;
    }
    snprintf(j->w.place, sizeof(j->w.place), "%s", r[0].name);
    snprintf(j->w.admin1, sizeof(j->w.admin1), "%s", r[0].admin1);
    snprintf(j->w.country, sizeof(j->w.country), "%s", r[0].country);
    j->w.lat = r[0].lat;
    j->w.lon = r[0].lon;
    j->w.configured = true;
    if (weather_fetch(&j->w, wx_fetched, j) != 0) wx_fetched(false, j);
}

/* did the user name this place?  a word of it (4 letters or more) in what
 * they said */
static bool said_place(const char *place)
{
    char low[600], w[64];
    size_t o = 0;
    for (const char *p = ag_text; *p && o < sizeof(low) - 1; p++) low[o++] = (char)tolower((unsigned char)*p);
    low[o] = 0;
    size_t l = 0;
    for (const char *p = place;; p++) {
        if (isalpha((unsigned char)*p)) { if (l < sizeof(w) - 1) w[l++] = (char)tolower((unsigned char)*p); continue; }
        if (l >= 4) { w[l] = 0; if (strstr(low, w)) return true; }
        l = 0;
        if (!*p) break;
    }
    /* a postcode said as digits */
    return strspn(place, "0123456789") == 4 && strstr(ag_text, place);
}

/* --------------------------------------------------------- functions --- */

/* one of AURA's functions; its result as JSON in res (or later: waiting++) */
static void run_tool(const char *id, const char *name, const char *args, char *res, size_t cap)
{
    double v;
    char sv[200];
    printf("aura: function %s %s\n", name, args);
    if (!strcmp(name, "open_app")) {
        if (!ja_str(args, "name", sv, sizeof(sv))) { snprintf(res, cap, "{\"error\":\"name is required\"}"); return; }
        char low[200];
        size_t l = 0;
        for (const char *p = sv; *p && l < sizeof(low) - 1; p++) low[l++] = (char)tolower((unsigned char)*p);
        low[l] = 0;
        capp_t *a = find_app(low);
        if (!a) { snprintf(res, cap, "{\"error\":\"no app called %s\"}", sv); return; }
        if (!strcmp(a->id, "terminal")) { snprintf(res, cap, "{\"error\":\"use open_terminal\"}"); return; }
        launch_me = a;
        lv_timer_t *lt = lv_timer_create(do_launch, 2500, NULL);   /* after she has said so */
        lv_timer_set_repeat_count(lt, 1);
        snprintf(res, cap, "{\"ok\":true,\"opening\":\"%s\"}", a->name);
    } else if (!strcmp(name, "set_brightness") || !strcmp(name, "set_volume")) {
        bool bright = name[4] == 'b';
        int cur = bright ? (app.backlight.present ? sys_backlight_get(&app.backlight) * 100 / (app.backlight.max ? app.backlight.max : 1) : -1)
                         : sound_volume_get();
        if (cur < 0) { snprintf(res, cap, "{\"error\":\"not available on this iPad\"}"); return; }
        int want = cur;
        if (ja_num(args, "percent", &v)) want = (int)v;
        else if (ja_str(args, "change", sv, sizeof(sv))) {
            if (!strcmp(sv, "up")) want = cur + 15;
            else if (!strcmp(sv, "down")) want = cur - 15;
            else if (!bright && !strcmp(sv, "mute")) want = 0;
            else if (!bright && !strcmp(sv, "unmute")) want = cur ? cur : 60;
            else { snprintf(res, cap, "{\"error\":\"change must be up or down\"}"); return; }
        } else { snprintf(res, cap, "{\"current_percent\":%d}", cur); return; }
        int lo = bright ? 5 : 0;
        want = want < lo ? lo : want > 100 ? 100 : want;
        if (bright) sys_backlight_set(&app.backlight, want * app.backlight.max / 100);
        else sound_volume_set(want);
        snprintf(res, cap, "{\"ok\":true,\"percent\":%d}", want);
    } else if (!strcmp(name, "get_status")) {
        ja_str(args, "what", sv, sizeof(sv));
        time_t now = time(NULL);
        struct tm tm;
        localtime_r(&now, &tm);
        if (!strcmp(sv, "battery"))
            snprintf(res, cap, stats.bat.present ? "{\"battery_percent\":%d,\"charging\":%s}" : "{\"error\":\"no battery reading\"}",
                     stats.bat.capacity, stats.bat.charger_online ? "true" : "false");
        else if (!clock_set()) snprintf(res, cap, "{\"error\":\"the clock is not set yet\"}");
        else {
            char b[64];
            strftime(b, sizeof(b), "%A %d %B %Y, %H:%M", &tm);
            snprintf(res, cap, "{\"local_time\":\"%s\"}", b);
        }
    } else if (!strcmp(name, "calculate")) {
        if (!ja_str(args, "expression", sv, sizeof(sv))) { snprintf(res, cap, "{\"error\":\"expression is required\"}"); return; }
        toks_t tt;
        tokenize(sv, &tt);
        char out[96];
        if (calc(&tt, out, sizeof(out))) snprintf(res, cap, "{\"result\":\"%s\"}", out);
        else snprintf(res, cap, "{\"error\":\"not a sum I can work out\"}");
    } else if (!strcmp(name, "set_timer")) {
        if (!ja_num(args, "seconds", &v) || v < 1 || v > 86400) { snprintf(res, cap, "{\"error\":\"seconds: 1 to 86400\"}"); return; }
        char req[64], out[160];
        snprintf(req, sizeof(req), "set a timer for %ld seconds", (long)v);
        toks_t tt;
        tokenize(req, &tt);
        timer_req(&tt, out, sizeof(out));
        snprintf(res, cap, "{\"ok\":true,\"said\":\"%s\"}", out);
    } else if (!strcmp(name, "cancel_timers") || !strcmp(name, "cancel_alarms")) {
        char out[160];
        toks_t tt;
        tokenize(name[7] == 't' ? "cancel the timers" : "cancel the alarms", &tt);
        if (name[7] == 't') timer_req(&tt, out, sizeof(out)); else alarm_req(&tt, "cancel the alarms", out, sizeof(out));
        snprintf(res, cap, "{\"ok\":true,\"said\":\"%s\"}", out);
    } else if (!strcmp(name, "set_alarm")) {
        double h, m;
        if (!ja_num(args, "hour", &h) || !ja_num(args, "minute", &m) || h < 0 || h > 23 || m < 0 || m > 59) {
            snprintf(res, cap, "{\"error\":\"hour 0-23 and minute 0-59 are required\"}");
            return;
        }
        char req[64], out[200];
        snprintf(req, sizeof(req), "set an alarm for %02d:%02d", (int)h, (int)m);
        toks_t tt;
        tokenize(req, &tt);
        alarm_req(&tt, req, out, sizeof(out));
        char oe[220];
        jesc(oe, sizeof(oe), out);
        snprintf(res, cap, "{\"said\":\"%s\"}", oe);
    } else if (!strcmp(name, "get_weather")) {
        res[0] = 0;
        bool other = ja_str(args, "place", sv, sizeof(sv)) && sv[0] && strcasecmp(sv, weather.place);
        if (other && !said_place(sv)) {
            /* a place the user never named (GPT-OSS filling it in): the saved one */
            printf("aura: get_weather: \"%s\" was not said: the saved place\n", sv);
            other = false;
        }
        if (!other && !weather.configured) {
            snprintf(res, cap, "{\"error\":\"no place is saved: ask the user which town, or to set it in the Weather app\"}");
            return;
        }
        wx_job_t *j = calloc(1, sizeof(*j));
        if (!j) { snprintf(res, cap, "{\"error\":\"out of memory\"}"); return; }
        snprintf(j->id, sizeof(j->id), "%s", id);
        j->saved = !other;
        waiting++;
        if (other) weather_search(sv, wx_found, j);
        else weather_fresh(wx_fetched, j);
    } else if (!strcmp(name, "open_terminal")) {
        aura_result_t dummy;
        need_admin("Terminal", apps_find("terminal"), &dummy);
        ag_kind = AURA_ADMIN;
        snprintf(res, cap, "{\"needs\":\"administrator\",\"note\":\"the password prompt is on screen; the user types it\"}");
    } else {
        snprintf(res, cap, "{\"error\":\"there is no function %s\"}", name);
    }
}

static void agent_ask(void);

static void agent_answer(const char *reply, aura_kind_t kind)
{
    aura_result_t r = {kind, ""};
    snprintf(r.reply, sizeof(r.reply), "%s", reply);
    /* the conversation remembers the exchange (not its function calls) */
    if (kind == AURA_DONE || kind == AURA_ADMIN) {
        if (nturns == TURNS) { memmove(turns, turns + 1, sizeof(turns[0]) * (TURNS - 1)); nturns--; }
        snprintf(turns[nturns][0], sizeof(turns[0][0]), "%s", ag_text);
        snprintf(turns[nturns][1], sizeof(turns[0][1]), "%s", reply);
        nturns++;
    }
    aura_reply_cb cb = ag_cb;
    ag_cb = NULL;
    if (cb) llm_done_kind(&r, cb);
}

static void agent_done(int status, const char *out, void *u)
{
    if (status != 0 || !out || !*out) {
        printf("aura: GPT-OSS %s\n", status == 4 ? "refused (key or quota)" : "unreachable");
        agent_answer("I couldn't reach my online brain just now. Simple commands still work.", AURA_UNKNOWN);
        return;
    }
    if (!strncmp(out, "say\t", 4)) { agent_answer(out + 4, ag_kind); return; }
    /* function calls, a line each: call ID NAME ARGS */
    if (++rounds > 4) { agent_answer("Sorry, I got tangled up there. Could you ask that another way?", AURA_UNKNOWN); return; }
    char *copy = strdup(out), *save = NULL;
    static char res[2400];
    dispatching = true;
    for (char *line = strtok_r(copy, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        if (strncmp(line, "call\t", 5)) continue;
        char *id = line + 5, *name = strchr(id, '\t'), *args;
        if (!name) continue;
        *name++ = 0;
        args = strchr(name, '\t');
        if (!args) continue;
        *args++ = 0;
        if (strlen(name) > 40 || strspn(name, "abcdefghijklmnopqrstuvwxyz_") != strlen(name)) continue;
        add_ex("call\t%s\t%s\t%s", id, name, args);
        res[0] = 0;
        run_tool(id, name, args, res, sizeof(res));
        if (res[0]) add_ex("result\t%s\t%s%s", id, res, "");
    }
    free(copy);
    dispatching = false;
    if (!waiting) agent_ask();
}

static void agent_continue(void) { agent_ask(); }

static void agent_ask(void)
{
    proc_cred_t c;
    FILE *f = NULL;
    if (!proc_aura_cred(&c)) goto fail;
    mkdir("/run/aura", 0755);
    f = fopen("/run/aura/conversation.new", "w");
    if (!f) goto fail;
    for (int i = nturns > 3 ? nturns - 3 : 0; i < nturns; i++) { one_line(f, "user", turns[i][0]); one_line(f, "assistant", turns[i][1]); }
    one_line(f, "user", ag_text);
    for (int i = 0; i < nex; i++) fprintf(f, "%s\n", ex[i]);
    fclose(f);
    if (chown("/run/aura/conversation.new", 0, c.gid) || chmod("/run/aura/conversation.new", 0640) ||
        rename("/run/aura/conversation.new", "/run/aura/conversation"))
        goto fail;
    if (proc_run_as("exec " CLOUD " ask /run/aura/conversation " TOOLS, &c, agent_done, NULL, NULL) == 0) return;
fail:
    agent_answer("I couldn't reach my online brain just now.", AURA_UNKNOWN);
}

static bool ag_weather;

/* "in Hobart", "at the coast", "for 7000": a place named -- then the
 * saved place's forecast is not handed over first (GPT-OSS looks it up) */
static bool names_place(const char *text)
{
    static const char *const pre[] = {" in ", " at ", " for ", " near ", " around "};
    for (unsigned i = 0; i < sizeof(pre) / sizeof(pre[0]); i++)
        for (const char *p = strstr(text, pre[i]); p; p = strstr(p + 1, pre[i])) {
            const char *w = p + strlen(pre[i]);
            if (!strncmp(w, "the ", 4)) w += 4;
            if (isupper((unsigned char)*w) || (strspn(w, "0123456789") == 4)) return true;
        }
    return false;
}

static void agent_start(const char *text, aura_reply_cb cb)
{
    snprintf(ag_text, sizeof(ag_text), "%s", text);
    ag_cb = cb;
    ag_kind = AURA_DONE;
    nex = rounds = waiting = 0;
    aura_result_t r = {AURA_PENDING, "Let me think."};
    cb(&r);
    toks_t t;
    tokenize(text, &t);
    ag_weather = weather_intent(&t);
    if (ag_weather && weather.configured && !names_place(text)) {
        /* a weather question: the saved place's forecast fetched first and
         * handed over, so the answer comes from it (GPT-OSS can still ask
         * for another place) */
        char res[64];
        add_ex("call\t%s\t%s\t%s", "prefetch", "get_weather", "{}");
        res[0] = 0;
        dispatching = true;
        run_tool("prefetch", "get_weather", "{}", res, sizeof(res));
        dispatching = false;
        if (res[0]) add_ex("result\t%s\t%s%s", "prefetch", res, "");
        if (waiting) return;        /* agent_continue() once it is here */
    }
    agent_ask();
}

/* the weather without GPT-OSS: fetched first if need be, then said plainly */
static aura_reply_cb lw_cb;
static void lw_done(bool ok, void *u)
{
    aura_result_t r = {AURA_DONE, ""};
    if (!ok) { r.kind = AURA_UNKNOWN; snprintf(r.reply, sizeof(r.reply), "I couldn't get the weather just now."); }
    else {
        char place[160];
        weather_place_label(&weather, place, sizeof(place));
        snprintf(r.reply, sizeof(r.reply), "In %s it's %.0f degrees and %s. Today %.0f to %.0f, with a %d%% chance of rain.",
                 weather.place, weather.temp, weather_text(weather.code), weather.tmin, weather.tmax,
                 weather.ndays ? weather.days[0].pop : 0);
    }
    if (lw_cb) llm_done_kind(&r, lw_cb);
    lw_cb = NULL;
}
static void local_weather(aura_reply_cb cb)
{
    lw_cb = cb;
    aura_result_t r = {AURA_PENDING, "Checking the weather."};
    cb(&r);
    weather_fresh(lw_done, NULL);
}

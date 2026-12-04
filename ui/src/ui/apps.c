#include "ui/apps.h"

#include "app.h"
#include "sys/proc.h"
#include "ui/theme.h"
#include "ui/ui.h"
#include "ui/ui.h"

#include <dirent.h>
#include <sys/stat.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAX_APPS 64

static capp_t apps[MAX_APPS];
static int napps;
static int ext_pid;
#define MAX_RECENT 8
static char recent[MAX_RECENT][32];     /* ids: the table is rebuilt under them */
static int nrecent;

static void remember(const char *id)
{
    /* these are not apps one comes back to */
    static const char *const skip[] = {"terminal", "power", "screenshot", "camera"};
    for (unsigned i = 0; i < sizeof(skip) / sizeof(skip[0]); i++) if (!strcmp(id, skip[i])) return;
    int j = 0;
    while (j < nrecent && strcmp(recent[j], id)) j++;
    if (j == nrecent && nrecent < MAX_RECENT) nrecent++;
    if (j >= MAX_RECENT) j = MAX_RECENT - 1;
    memmove(recent[1], recent[0], sizeof(recent[0]) * j);
    snprintf(recent[0], sizeof(recent[0]), "%s", id);
}

int apps_recent(capp_t **out, int max)
{
    int n = 0;
    for (int i = 0; i < nrecent && n < max; i++) {
        capp_t *a = apps_find(recent[i]);
        if (a) out[n++] = a;
    }
    return n;
}

void apps_recent_clear(void) { nrecent = 0; }

int apps_count_games(void)
{
    int n = 0;
    for (int i = 0; i < napps; i++) n += apps[i].game;
    return n;
}

const char *tsize_name(tsize_t s)
{
    static const char *const n[] = {"small", "medium", "wide", "large"};
    return s < TS_COUNT ? n[s] : "medium";
}

bool tsize_parse(const char *s, tsize_t *out)
{
    for (int i = 0; i < TS_COUNT; i++)
        if (!strcmp(s, tsize_name(i))) { *out = i; return true; }
    return false;
}

static void screenshot(void)
{
    char path[64];
    if (ui_screenshot(path, sizeof(path)) == 0) {
        char m[96];
        snprintf(m, sizeof(m), "Saved %s", path);
        ui_toast(m);
        ui_notify("image", "Screenshot", m);
    } else {
        ui_toast("Could not write the screenshot to /root");
    }
}

static void cameras(void)
{
    int n = 0;
    char p[32], m[96];
    for (int i = 0; i < 4; i++) { snprintf(p, sizeof(p), "/dev/video%d", i); if (!access(p, F_OK)) n++; }
    if (n) snprintf(m, sizeof(m), "%d cameras found (V4L2); a viewer is not in this version", n);
    else snprintf(m, sizeof(m), "No cameras found");
    ui_toast(m);
}

static capp_t *add(const char *id, const char *name, const char *ic, uint32_t color, live_t live,
                   unsigned sizes, tsize_t def, void (*open)(void))
{
    if (napps >= MAX_APPS) return NULL;
    capp_t *a = &apps[napps++];
    memset(a, 0, sizeof(*a));
    snprintf(a->id, sizeof(a->id), "%s", id);
    snprintf(a->name, sizeof(a->name), "%s", name);
    snprintf(a->icon, sizeof(a->icon), "%s", ic);
    a->color = color;
    a->live = live;
    a->sizes = sizes;
    a->def_size = def;
    a->open = open;
    a->fullscreen = true;
    return a;
}

capp_t *apps_find(const char *id)
{
    for (int i = 0; i < napps; i++)
        if (!strcmp(apps[i].id, id)) return &apps[i];
    return NULL;
}

static void load_manifest(const char *path, const char *id)
{
    FILE *f = fopen(path, "r");
    if (!f) return;
    char name[48] = "", icon[24] = "square", color[16] = "#3a4a78", exec[256] = "", sizes[64] = "small,medium", fs[8] = "yes",
         version[16] = "", type[16] = "app", cover[160] = "", web[200] = "";
    char line[320];
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        sscanf(line, "name=%47[^\n]", name);
        sscanf(line, "icon=%23s", icon);
        sscanf(line, "color=%15s", color);
        sscanf(line, "exec=%255[^\n]", exec);
        sscanf(line, "sizes=%63s", sizes);
        sscanf(line, "fullscreen=%7s", fs);
        sscanf(line, "version=%15s", version);
        sscanf(line, "type=%15s", type);
        sscanf(line, "cover=%159[^\n]", cover);
        sscanf(line, "web=%199[^\n]", web);
    }
    fclose(f);
    /* a web app: its conf must be its own, in its package */
    char own[96];
    snprintf(own, sizeof(own), "/usr/local/slate/apps/%s/app.conf", id);
    bool is_web = !strcmp(type, "web") && !strcmp(web, own);
    if (is_web) snprintf(exec, sizeof(exec), "web");
    if (!name[0] || !exec[0]) {
        printf("apps: %s: needs name= and exec= -- skipped\n", path);
        return;
    }
    capp_t *a = apps_find(id);
    live_t live = a ? a->live : LIVE_NONE;   /* a manifest may replace a built-in (AURA) */
    if (!a) a = add(id, name, "square", 0x3a4a78, LIVE_NONE, 0, TS_SMALL, NULL);
    if (!a) return;
    snprintf(a->name, sizeof(a->name), "%s", name);
    a->live = live;
    a->open = NULL;
    snprintf(a->exec, sizeof(a->exec), "%s", exec);
    a->fullscreen = strcmp(fs, "no") != 0;
    if (icon_dsc(icon, 20)) snprintf(a->icon, sizeof(a->icon), "%s", icon);
    snprintf(a->version, sizeof(a->version), "%s", version);
    a->game = !strcmp(type, "game");
    snprintf(a->web, sizeof(a->web), "%s", is_web ? web : "");
    snprintf(a->cover, sizeof(a->cover), "%s", cover[0] == '/' ? cover : "");
    a->installed = strstr(exec, "/usr/local/slate/apps/") != NULL || is_web;
    if (color[0] == '#') a->color = (uint32_t)strtoul(color + 1, NULL, 16);
    a->sizes = 0;
    char *save, *tok = strtok_r(sizes, ",", &save);
    for (; tok; tok = strtok_r(NULL, ",", &save)) {
        tsize_t s;
        if (tsize_parse(tok, &s)) a->sizes |= TS_BIT(s);
    }
    if (!a->sizes) a->sizes = TS_BIT(TS_SMALL) | TS_BIT(TS_MEDIUM);
    a->def_size = (a->sizes & TS_BIT(TS_MEDIUM)) ? TS_MEDIUM : TS_SMALL;
    printf("apps: %s from %s\n", a->name, path);
}

static void load_dir(const char *dir)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    while (d && (e = readdir(d))) {
        size_t n = strlen(e->d_name);
        if (n < 5 || n > 36 || strcmp(e->d_name + n - 4, ".app")) continue;
        char id[32], path[300];
        snprintf(id, sizeof(id), "%.*s", (int)(n - 4), e->d_name);
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        load_manifest(path, id);
    }
    if (d) closedir(d);
}

static int by_name(const void *a, const void *b)
{
    return strcasecmp(((const capp_t *)a)->name, ((const capp_t *)b)->name);
}

void apps_init(void)
{
    const unsigned S = TS_BIT(TS_SMALL), M = TS_BIT(TS_MEDIUM), W = TS_BIT(TS_WIDE), L = TS_BIT(TS_LARGE);
    napps = 0;
    /* the colours: bright and a little desaturated, as on the approved design */
    add("clock", "Clock", "clock", 0x2f7fd6, LIVE_CLOCK, S | M | W | L, TS_LARGE, ui_show_clock);
    add("weather", "Weather", "cloud-moon", 0x22a2a6, LIVE_WEATHER, S | M | W | L, TS_WIDE, ui_show_weather);
    add("calendar", "Calendar", "calendar", 0x8a4fd8, LIVE_CALENDAR, S | M | W, TS_MEDIUM, ui_show_calendar);
    add("aura", "AURA", "sparkles", 0x5a3fd6, LIVE_AURA, S | M | W | L, TS_LARGE, ui_show_aura);
    add("music", "Music", "music", 0xd14d8e, LIVE_MUSIC, S | M | W | L, TS_WIDE, ui_show_music);
    add("settings", "Settings", "settings", 0x5b6075, LIVE_NONE, S | M, TS_SMALL, ui_show_settings);
    add("wifi", "Wi-Fi", "wifi", 0x2f86e0, LIVE_NONE, S | M, TS_SMALL, ui_show_wifi);
    add("files", "Files", "folder", 0x3aa35a, LIVE_NONE, S | M, TS_SMALL, ui_show_files);
    add("photos", "Photos", "image", 0xe09a2c, LIVE_NONE, S | M, TS_SMALL, ui_show_photos);
    add("notes", "Notes", "notebook-pen", 0x8aa43a, LIVE_NONE, S | M, TS_SMALL, ui_show_notes);
    add("calculator", "Calculator", "calculator", 0x4d6f9e, LIVE_NONE, S | M, TS_SMALL, ui_show_calculator);
    add("terminal", "Terminal", "terminal", 0x2a8a76, LIVE_NONE, S | M, TS_SMALL, ui_confirm_exit);
    add("games", "Games", "gamepad-2", 0x3d4fb8, LIVE_NONE, S | M | W, TS_SMALL, ui_show_games);
    add("store", "Slate Store", "shopping-bag", 0x6a3fe0, LIVE_STORE, S | M | W, TS_SMALL, ui_show_store);
    add("camera", "Camera", "camera", 0x3c8f4a, LIVE_NONE, S | M, TS_SMALL, cameras);
    add("screenshot", "Screenshot", "image", 0xc77a1c, LIVE_NONE, S | M, TS_SMALL, screenshot);
    add("power", "Power", "power", 0xb8323a, LIVE_NONE, S | M, TS_SMALL, ui_power_menu);
    load_dir("/usr/share/cascadia/apps");
    load_dir("/etc/cascadia-ui/apps");
    qsort(apps, napps, sizeof(apps[0]), by_name);
}

void apps_reload(void)
{
    if (ext_pid) return;     /* a running app's entry must not move under it */
    /* Start holds pointers into the table: it rebuilds from the ids */
    apps_init();
    start_apps_changed();
}

int apps_count(void) { return napps; }
capp_t *apps_get(int i) { return i >= 0 && i < napps ? &apps[i] : NULL; }

static void ext_done(int status, const char *out, void *user)
{
    capp_t *a = user;
    printf("apps: %s ended (status %d)\n", a->name, status);
    if (a->web[0] && status == 3)
        ui_toast("Web apps need the web runtime, which this iPad does not have yet (docs/WEB.md)");
    if (a->fullscreen && ext_pid) app_resume();
    ext_pid = 0;
}

bool apps_external_running(void) { return ext_pid > 0; }

void apps_external_stop(void)
{
    if (ext_pid > 0) {
        printf("apps: Home -- ending pid %d\n", ext_pid);
        kill(-ext_pid, SIGTERM);
    }
}

void apps_launch(capp_t *a)
{
    if (!a) return;
    remember(a->id);
    if (a->open) { a->open(); return; }
    if (ext_pid) { ui_toast("Another app is running"); return; }
    if (a->web[0]) {
        /* a web app: Slate OS's own session script (root: it starts Xorg),
         * which runs the browser as slate -- nothing from the package runs */
        char cmd[400];
        snprintf(cmd, sizeof(cmd), "exec /usr/local/bin/slate-web-session %s %s", a->id, a->web);
        int pid = 0;
        if (proc_run_pid(cmd, ext_done, a, &pid) != 0) { ui_toast("Could not start it"); return; }
        printf("apps: %s started (web, pid %d)\n", a->name, pid);
        ext_pid = pid;
        app_suspend();
        return;
    }
    /* never as root: as "slate", with its own data directory
     * (docs/SECURITY.md).  No such user: it does not run at all. */
    proc_cred_t cred;
    if (!proc_app_cred(&cred)) { ui_toast("No app user (slate): apps do not run as root"); return; }
    char dir[160];
    snprintf(dir, sizeof(dir), "%s/data", cred.home);
    mkdir(cred.home, 0700);
    mkdir(dir, 0700);
    snprintf(cred.data, sizeof(cred.data), "%s/%s", dir, a->id);
    mkdir(cred.data, 0700);
    if (chown(cred.home, cred.uid, cred.gid) || chown(dir, cred.uid, cred.gid) || chown(cred.data, cred.uid, cred.gid)) {
        ui_toast("Could not make the app's data directory");
        return;
    }
    int pid = 0;
    if (proc_run_as(a->exec, &cred, ext_done, a, &pid) != 0) { ui_toast("Could not start it"); return; }
    printf("apps: %s started (pid %d, uid %u): %s\n", a->name, pid, cred.uid, a->exec);
    ext_pid = pid;
    if (a->fullscreen) app_suspend();
    else ui_toast("Started");
}

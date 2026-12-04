/*
 * Wallpaper and appearance (Settings > Personalisation > Wallpaper).
 *
 * What is shown:
 *   - the default Slate OS wallpaper (/usr/share/slate/wallpaper.bin);
 *   - solid black;
 *   - or a picture from the library, /home/slate/Wallpapers.  That is
 *     where imports land: from Photos or Files, from a URL, or through
 *     the Wi-Fi transfer page.
 * A picture is checked and decoded by slate-image as the user slate (never
 * root), at the screen's size in Fill, Fit or Centre, dimmed 0-80%, and
 * cached as raw XRGB8888 in /etc/cascadia-ui/wallpaper.bin, which Start
 * maps.  Tiles: their transparency, and one colour for all of them or each
 * app's own.  Preferences: /etc/cascadia-ui/appearance.conf.  None of it
 * needs the administrator or a restart.
 *
 * /etc/cascadia-ui and /home/slate are both in slate-state, so they keep
 * across boots the same way as everything else.
 */
#include "app.h"
#include "sys/proc.h"
#include "ui/apps.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <signal.h>
#include <unistd.h>

#define CONF "/etc/cascadia-ui/appearance.conf"
#define CACHE "/etc/cascadia-ui/wallpaper.bin"
#define DEFAULT_WP "/usr/share/slate/wallpaper.bin"
#define IMAGE_TOOL "/usr/local/bin/slate-image"
#define TRANSFER_TOOL "/usr/local/bin/slate-transfer"
#define LIB "/home/slate/Wallpapers"
#define TRANSFER_PORT 8080

appearance_t appearance;
static const appearance_t defaults = {WP_DEFAULT, "", WM_FILL, 0, 87, 0};

/* --------------------------------------------------------- preferences --- */

static const char *mode_name(wp_mode_t m) { return m == WM_FIT ? "fit" : m == WM_CENTRE ? "centre" : "fill"; }

static void load_conf(void)
{
    appearance = defaults;
    FILE *f = fopen(CONF, "r");
    if (!f) return;
    char line[320], v[256];
    int n;
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\n")] = 0;
        if (sscanf(line, "wallpaper=%255s", v) == 1) {
            if (!strcmp(v, "black")) appearance.kind = WP_BLACK;
            else if (!strcmp(v, "default")) appearance.kind = WP_DEFAULT;
            else { appearance.kind = WP_IMAGE; snprintf(appearance.path, sizeof(appearance.path), "%s", line + 10); }
        } else if (sscanf(line, "mode=%255s", v) == 1) {
            appearance.mode = !strcmp(v, "fit") ? WM_FIT : !strcmp(v, "centre") ? WM_CENTRE : WM_FILL;
        } else if (sscanf(line, "dim=%d", &n) == 1) appearance.dim = n < 0 ? 0 : n > 80 ? 80 : n;
        else if (sscanf(line, "tile_opacity=%d", &n) == 1) appearance.tile_opa = n < 40 ? 40 : n > 100 ? 100 : n;
        else if (sscanf(line, "tile_color=#%6x", (unsigned *)&appearance.tile_color) == 1) {}
    }
    fclose(f);
    if (appearance.kind == WP_IMAGE && access(appearance.path, R_OK)) {
        printf("appearance: %s is gone: the default wallpaper\n", appearance.path);
        appearance.kind = WP_DEFAULT;
    }
}

static void save_conf(void)
{
    mkdir("/etc/cascadia-ui", 0755);
    FILE *f = fopen(CONF ".new", "w");
    if (!f) return;
    fprintf(f, "# Slate OS appearance (Settings > Personalisation > Wallpaper)\n");
    fprintf(f, "wallpaper=%s\n", appearance.kind == WP_BLACK ? "black" : appearance.kind == WP_DEFAULT ? "default" : appearance.path);
    fprintf(f, "mode=%s\ndim=%d\ntile_opacity=%d\n", mode_name(appearance.mode), appearance.dim, appearance.tile_opa);
    if (appearance.tile_color) fprintf(f, "tile_color=#%06x\n", (unsigned)appearance.tile_color);
    if (fclose(f) == 0) rename(CONF ".new", CONF);
}

int appearance_tile_opa(void) { return appearance.tile_opa * 255 / 100; }
uint32_t appearance_tile_color(uint32_t app_color) { return appearance.tile_color ? appearance.tile_color : app_color; }

/* ------------------------------------------------------------ pictures --- */

static int W, H;

bool appearance_is_picture(const char *name)
{
    const char *e = strrchr(name, '.');
    return e && (!strcasecmp(e, ".png") || !strcasecmp(e, ".jpg") || !strcasecmp(e, ".jpeg") || !strcasecmp(e, ".bmp") ||
                 !strcasecmp(e, ".ppm"));
}

/* path decoded by slate-image (as slate) into a malloc'd w x h XRGB buffer */
uint8_t *appearance_decode(const char *path, const char *mode, int w, int h, char *why, int len)
{
    proc_cred_t cred;
    if (!proc_app_cred(&cred)) { snprintf(why, len, "No app user to decode it as"); return NULL; }
    int in = open(path, O_RDONLY | O_CLOEXEC);
    if (in < 0) { snprintf(why, len, "Cannot open it"); return NULL; }
    mkdir("/run/slate", 0700);
    char tmp[] = "/run/slate/image-XXXXXX";
    int out = mkostemp(tmp, O_CLOEXEC);
    if (out < 0) { close(in); snprintf(why, len, "No room in /run"); return NULL; }
    unlink(tmp);
    char ws[16], hs[16];
    snprintf(ws, sizeof(ws), "%d", w);
    snprintf(hs, sizeof(hs), "%d", h);
    const char *argv[] = {IMAGE_TOOL, mode, ws, hs, NULL};
    int st = proc_filter_as(argv, in, out, &cred, 30);
    close(in);
    size_t need = (size_t)w * h * 4;
    uint8_t *px = NULL;
    if (st == 0 && lseek(out, 0, SEEK_END) == (off_t)need) {
        px = malloc(need);
        if (px && pread(out, px, need, 0) != (ssize_t)need) { free(px); px = NULL; }
    }
    close(out);
    if (!px) snprintf(why, len, st == 0 ? "Out of memory" : "Not a picture Slate OS can read (PNG, JPEG, BMP; 24 MP at most)");
    return px;
}

/* the wallpaper as it would be: a malloc'd W x H buffer, or NULL for black */
static uint8_t *render(const appearance_t *a, char *why, int len)
{
    size_t need = (size_t)W * H * 4;
    uint8_t *px = NULL;
    if (a->kind == WP_BLACK) return NULL;
    if (a->kind == WP_DEFAULT) {
        int fd = open(DEFAULT_WP, O_RDONLY | O_CLOEXEC);
        if (fd >= 0 && lseek(fd, 0, SEEK_END) == (off_t)need && (px = malloc(need)) && pread(fd, px, need, 0) != (ssize_t)need) {
            free(px);
            px = NULL;
        }
        if (fd >= 0) close(fd);
        if (!px) snprintf(why, len, "No default wallpaper in this image");
    } else {
        px = appearance_decode(a->path, mode_name(a->mode), W, H, why, len);
    }
    return px;
}

void appearance_dim(uint8_t *dst, const uint8_t *src, int dim)
{
    size_t n = (size_t)W * H * 4;
    unsigned k = (unsigned)(100 - dim) * 256 / 100;
    for (size_t i = 0; i < n; i += 4) {
        dst[i] = (uint8_t)(src[i] * k >> 8);
        dst[i + 1] = (uint8_t)(src[i + 1] * k >> 8);
        dst[i + 2] = (uint8_t)(src[i + 2] * k >> 8);
        dst[i + 3] = 0xff;
    }
}

/* --------------------------------------------------- the shown wallpaper --- */

static lv_image_dsc_t shown;
static void *shown_map;

static void map_cache(void)
{
    if (shown_map) { munmap(shown_map, shown.data_size); shown_map = NULL; }
    memset(&shown, 0, sizeof(shown));
    if (appearance.kind == WP_BLACK) return;
    size_t need = (size_t)W * H * 4;
    int fd = open(CACHE, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;
    if (lseek(fd, 0, SEEK_END) == (off_t)need) {
        void *m = mmap(NULL, need, PROT_READ, MAP_SHARED, fd, 0);
        if (m != MAP_FAILED) shown_map = m;
    }
    close(fd);
    if (!shown_map) return;
    shown.header.magic = LV_IMAGE_HEADER_MAGIC;
    shown.header.cf = LV_COLOR_FORMAT_XRGB8888;
    shown.header.w = W;
    shown.header.h = H;
    shown.header.stride = W * 4;
    shown.data_size = need;
    shown.data = shown_map;
}

const lv_image_dsc_t *appearance_wallpaper(void) { return shown_map ? &shown : NULL; }

static int write_cache(const uint8_t *px)
{
    if (!px) { unlink(CACHE); return 0; }
    size_t need = (size_t)W * H * 4;
    int fd = open(CACHE ".new", O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return -1;
    bool ok = write(fd, px, need) == (ssize_t)need;
    if (close(fd) != 0 || !ok) { unlink(CACHE ".new"); return -1; }
    return rename(CACHE ".new", CACHE);
}

/* a: what to show; base: already rendered, undimmed (or NULL to render it) */
int appearance_apply(const appearance_t *a, const uint8_t *base, char *why, int len)
{
    uint8_t *own = NULL;
    if (a->kind != WP_BLACK && !base) {
        own = render(a, why, len);
        if (!own) return -1;
        base = own;
    }
    uint8_t *px = NULL;
    if (base) {
        px = malloc((size_t)W * H * 4);
        if (!px) { free(own); snprintf(why, len, "Out of memory"); return -1; }
        appearance_dim(px, base, a->dim);
    }
    free(own);
    int r = write_cache(px);
    free(px);
    if (r != 0) { snprintf(why, len, "Could not write %s", CACHE); return -1; }
    appearance = *a;
    save_conf();
    map_cache();
    start_appearance_changed();
    printf("appearance: %s, %s, dim %d%%, tiles %d%%%s\n",
           a->kind == WP_BLACK ? "black" : a->kind == WP_DEFAULT ? "default wallpaper" : a->path, mode_name(a->mode), a->dim,
           a->tile_opa, a->tile_color ? ", one colour" : "");
    return 0;
}

/* tiles only: no picture to process */
void appearance_set_tiles(int opa_pct, uint32_t color)
{
    appearance.tile_opa = opa_pct;
    appearance.tile_color = color;
    save_conf();
    start_appearance_changed();
}

void appearance_reset(void)
{
    char why[96];
    if (appearance_apply(&defaults, NULL, why, sizeof(why)) != 0) ui_toast(why);
    else ui_toast("Default appearance restored");
}

void appearance_init(void)
{
    W = lv_display_get_horizontal_resolution(NULL);
    H = lv_display_get_vertical_resolution(NULL);
    load_conf();
    /* the cache is the wallpaper as last applied; without one (a fresh
     * boot, or the default never changed) it is made from the source */
    struct stat st;
    if (appearance.kind != WP_BLACK && (stat(CACHE, &st) != 0 || st.st_size != (off_t)W * H * 4)) {
        char why[96];
        appearance_t a = appearance;
        if (appearance_apply(&a, NULL, why, sizeof(why)) != 0) {
            printf("appearance: %s -- the default\n", why);
            a = defaults;
            a.tile_opa = appearance.tile_opa;
            a.tile_color = appearance.tile_color;
            appearance_apply(&a, NULL, why, sizeof(why));
        }
        return;
    }
    map_cache();
}

/* ------------------------------------------------------------ library --- */

/* a library of its own for slate: imports go there, slate-transfer writes there */
static int lib_dir(void)
{
    proc_cred_t c;
    if (!proc_app_cred(&c)) return -1;
    mkdir("/home/slate", 0700);
    mkdir(LIB, 0755);
    if (chown(LIB, c.uid, c.gid)) return -1;
    return 0;
}

/* src copied into the library (as is: it is decoded when it is used); the
 * new path in out.  A file already in the library is used where it is. */
int appearance_import(const char *src, char *out, int len)
{
    if (!strncmp(src, LIB "/", sizeof(LIB))) { snprintf(out, len, "%s", src); return 0; }
    if (lib_dir()) return -1;
    struct stat st;
    if (stat(src, &st) || !S_ISREG(st.st_mode) || st.st_size > (32 << 20)) return -1;
    const char *b = strrchr(src, '/');
    b = b ? b + 1 : src;
    char name[96];
    snprintf(name, sizeof(name), "%.80s", b);
    for (char *p = name; *p; p++) if (*p == '/' || *p == ' ') *p = '_';
    snprintf(out, len, "%s/%s", LIB, name);
    char *dot = strrchr(name, '.');
    for (int i = 2; access(out, F_OK) == 0 && i < 1000; i++)
        snprintf(out, len, "%s/%.*s-%d%s", LIB, dot ? (int)(dot - name) : (int)strlen(name), name, i, dot ? dot : "");
    int in = open(src, O_RDONLY | O_CLOEXEC), o = open(out, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    char buf[65536];
    ssize_t r;
    bool ok = in >= 0 && o >= 0;
    while (ok && (r = read(in, buf, sizeof(buf))) > 0) ok = write(o, buf, r) == r;
    if (in >= 0) close(in);
    if (o >= 0) close(o);
    if (!ok) { unlink(out); return -1; }
    proc_cred_t c;
    if (proc_app_cred(&c)) { if (chown(out, c.uid, c.gid)) {} }
    return 0;
}

int appearance_library(char names[][160], int max)
{
    DIR *d = opendir(LIB);
    struct dirent *e;
    int n = 0;
    while (d && (e = readdir(d)) && n < max) {
        if (e->d_name[0] == '.' || !appearance_is_picture(e->d_name)) continue;
        snprintf(names[n++], 160, "%s/%s", LIB, e->d_name);
    }
    if (d) closedir(d);
    return n;
}

/* ------------------------------------------------------- download --- */

static char dl_path[200];
static void (*dl_done)(const char *path, const char *why);

static void downloaded(int status, const char *out, void *user)
{
    struct stat st;
    const char *why = NULL;
    unsigned char head[8] = {0};
    int fd = open(dl_path, O_RDONLY | O_CLOEXEC);
    if (fd >= 0) { if (read(fd, head, sizeof(head)) < 3) {} close(fd); }
    if (stat(dl_path, &st) != 0 || st.st_size == 0) why = "The download failed (address, network or certificate)";
    else if (st.st_size > (20 << 20)) why = "Larger than 20 MB";
    else if (!(!memcmp(head, "\x89PNG", 4) || (head[0] == 0xff && head[1] == 0xd8) || (head[0] == 'B' && head[1] == 'M')))
        why = "That address is not a PNG, JPEG or BMP picture";
    if (why) unlink(dl_path);
    if (dl_done) dl_done(why ? NULL : dl_path, why);
}

/* url into the library, as slate, at most 20 MB; done(path or NULL, why) */
int appearance_download(const char *url, void (*done)(const char *path, const char *why))
{
    if (strncmp(url, "https://", 8) && strncmp(url, "http://", 7)) return -1;
    if (strlen(url) > 400 || strspn(url, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789:/?#[]@!$&()*+,;=._~%-") != strlen(url))
        return -1;
    if (lib_dir()) return -1;
    /* a name: the URL's last part if it is a picture's, else a fresh one */
    const char *q = strchr(url + 8, '/');
    char base[80] = "";
    if (q) {
        const char *b = strrchr(q, '/') + 1;
        int l = (int)strcspn(b, "?#");
        snprintf(base, sizeof(base), "%.*s", l < 60 ? l : 60, b);
        for (char *p = base; *p; p++) if (!strchr("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-", *p)) *p = '_';
    }
    if (!appearance_is_picture(base) || base[0] == '.') {
        unsigned r = 0;
        if (getrandom(&r, sizeof(r), 0) != sizeof(r)) r = (unsigned)app_now_us();
        snprintf(base, sizeof(base), "download-%06u.jpg", r % 1000000);
    }
    snprintf(dl_path, sizeof(dl_path), "%s/%s", LIB, base);
    for (int i = 2; access(dl_path, F_OK) == 0 && i < 1000; i++) snprintf(dl_path, sizeof(dl_path), "%s/%d-%s", LIB, i, base);
    proc_cred_t c;
    if (!proc_app_cred(&c)) return -1;
    char cmd[700];
    /* busybox wget over OpenSSL: certificates are checked (and that stays so) */
    snprintf(cmd, sizeof(cmd), "wget -q -T 30 -O - '%s' | head -c 20971521 > '%s'", url, dl_path);
    dl_done = done;
    return proc_run_as(cmd, &c, downloaded, NULL, NULL);
}

/* ------------------------------------------------------ Wi-Fi transfer --- */

static int tr_pid;
static char tr_pin[8];

static void tr_ended(int status, const char *out, void *user)
{
    printf("appearance: the transfer page ended (%d)\n", status);
    tr_pid = 0;
}

const char *appearance_transfer_pin(void) { return tr_pid ? tr_pin : NULL; }
int appearance_transfer_port(void) { return TRANSFER_PORT; }

int appearance_transfer_start(void)
{
    if (tr_pid) return 0;
    if (lib_dir()) return -1;
    unsigned r;
    if (getrandom(&r, sizeof(r), 0) != sizeof(r)) return -1;
    snprintf(tr_pin, sizeof(tr_pin), "%06u", r % 1000000);
    proc_cred_t c;
    if (!proc_app_cred(&c)) return -1;
    char cmd[200];
    snprintf(cmd, sizeof(cmd), "SLATE_PIN=%s exec " TRANSFER_TOOL " %d " LIB, tr_pin, TRANSFER_PORT);
    return proc_run_as(cmd, &c, tr_ended, NULL, &tr_pid);
}

void appearance_transfer_stop(void)
{
    if (tr_pid > 0) kill(-tr_pid, SIGTERM);
}

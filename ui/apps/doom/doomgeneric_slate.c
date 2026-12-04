/*
 * doomgeneric on Slate OS: the Linux framebuffer and the touchscreen.
 *
 * Doom draws 640x400; this scales it 1.6x to 1024x640 (nearest) with a band
 * of 64 px above and below for buttons, composes picture and buttons in a
 * cached frame and copies that to the framebuffer, a row at a time -- the
 * uncached framebuffer is only written, once a frame, and the buttons never
 * flicker.  Touch controls are
 * drawn over the picture: a D-pad bottom left (forward, back, turn), Fire
 * and Use bottom right; Menu, Enter, Yes, Map and Weapon in the top band,
 * Strafe left/right and Run in the bottom band.  Every finger counts
 * (multi-touch slots), so moving and firing at once works.
 *
 * Run by Slate OS as a fullscreen app: the shell steps aside, and Home
 * pressed three times ends this (SIGTERM).  Run from the console, it takes
 * the console (KD_GRAPHICS) and gives it back on the way out.
 */
#include "doomgeneric.h"
#include "doomkeys.h"

#include <dirent.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define SW 1024
#define SH 768
#define TOP 64              /* the picture's top on the screen */
#define PH 640              /* the picture's height */
#define MAXT 10             /* fingers */

static uint8_t *fbmem;
static int fbstride, fbw, fbh;
static int tfd = -1, vtfd = -1;
static int minx, maxx, miny, maxy;
static uint32_t frame[SW * SH];     /* composed here, then copied out */
static int xmap[SW];

/* ------------------------------------------------------------ buttons --- */

typedef struct { const char *label; int x, y, w, h; unsigned char key; int round; } button_t;
enum { B_UP, B_DOWN, B_LEFT, B_RIGHT, B_FIRE, B_USE, B_MENU, B_ENTER, B_YES, B_MAP, B_WPN, B_SL, B_SR, B_RUN, NB };
static button_t btn[NB] = {
    [B_UP] = {"", 100, 470, 100, 90, KEY_UPARROW, 0},
    [B_DOWN] = {"", 100, 610, 100, 90, KEY_DOWNARROW, 0},
    [B_LEFT] = {"<", 10, 540, 90, 100, KEY_LEFTARROW, 0},
    [B_RIGHT] = {">", 200, 540, 90, 100, KEY_RIGHTARROW, 0},
    [B_FIRE] = {"FIRE", 860, 520, 150, 150, KEY_FIRE, 1},
    [B_USE] = {"USE", 720, 590, 120, 100, KEY_USE, 1},
    [B_MENU] = {"MENU", 10, 8, 130, 48, KEY_ESCAPE, 0},
    [B_ENTER] = {"OK", 150, 8, 110, 48, KEY_ENTER, 0},
    [B_YES] = {"Y", 270, 8, 70, 48, 'y', 0},
    [B_MAP] = {"MAP", 884, 8, 130, 48, KEY_TAB, 0},
    [B_WPN] = {"WPN", 744, 8, 130, 48, 0, 0},
    [B_SL] = {"<<", 10, 712, 150, 48, KEY_STRAFE_L, 0},
    [B_SR] = {">>", 864, 712, 150, 48, KEY_STRAFE_R, 0},
    [B_RUN] = {"RUN", 440, 712, 144, 48, KEY_RSHIFT, 0},
};
static int held[NB];
static int run_on;
static int weapon = 1;

/* finger -> button, per multi-touch slot */
static int slot, tx[MAXT], ty[MAXT], tdown[MAXT], tbtn[MAXT];

/* -------------------------------------------------------- key events --- */

static struct { int pressed; unsigned char key; } q[64];
static int qh, qt;

static void push(int pressed, unsigned char key)
{
    if (!key) return;
    int n = (qt + 1) % 64;
    if (n == qh) return;
    q[qt].pressed = pressed;
    q[qt].key = key;
    qt = n;
}

int DG_GetKey(int *pressed, unsigned char *key)
{
    if (qh == qt) return 0;
    *pressed = q[qh].pressed;
    *key = q[qh].key;
    qh = (qh + 1) % 64;
    return 1;
}

/* ------------------------------------------------------------ the font --- */

/* 5x7, only the letters the buttons use */
static const struct { char c; uint8_t r[7]; } font[] = {
    {'A', {14, 17, 17, 31, 17, 17, 17}}, {'C', {14, 17, 16, 16, 16, 17, 14}}, {'E', {31, 16, 16, 30, 16, 16, 31}},
    {'F', {31, 16, 16, 30, 16, 16, 16}}, {'I', {14, 4, 4, 4, 4, 4, 14}},      {'K', {17, 18, 20, 24, 20, 18, 17}},
    {'M', {17, 27, 21, 21, 17, 17, 17}}, {'N', {17, 25, 21, 19, 17, 17, 17}}, {'O', {14, 17, 17, 17, 17, 17, 14}},
    {'P', {30, 17, 17, 30, 16, 16, 16}}, {'R', {30, 17, 17, 30, 20, 18, 17}}, {'S', {15, 16, 16, 14, 1, 1, 30}},
    {'U', {17, 17, 17, 17, 17, 17, 14}}, {'W', {17, 17, 17, 21, 21, 21, 10}}, {'Y', {17, 17, 10, 4, 4, 4, 4}},
    {'<', {2, 4, 8, 16, 8, 4, 2}},       {'>', {8, 4, 2, 1, 2, 4, 8}},       {'1', {4, 12, 4, 4, 4, 4, 14}},
    {'2', {14, 17, 1, 2, 4, 8, 31}},     {'3', {30, 1, 1, 14, 1, 1, 30}},    {'4', {2, 6, 10, 18, 31, 2, 2}},
    {'5', {31, 16, 30, 1, 1, 17, 14}},   {'6', {6, 8, 16, 30, 17, 17, 14}},  {'7', {31, 1, 2, 4, 8, 8, 8}},
};

static void put(int x, int y, uint32_t c, int a)
{
    if (x < 0 || y < 0 || x >= SW || y >= SH) return;
    uint32_t *p = frame + (size_t)y * SW + x;
    if (a >= 255) { *p = c; return; }
    uint32_t d = *p;
    uint32_t rb = ((c & 0xff00ff) * a + (d & 0xff00ff) * (255 - a)) >> 8 & 0xff00ff;
    uint32_t g = ((c & 0x00ff00) * a + (d & 0x00ff00) * (255 - a)) >> 8 & 0x00ff00;
    *p = rb | g;
}

static void text(int cx, int cy, const char *s, int scale, uint32_t c)
{
    int n = (int)strlen(s), w = n * 6 * scale - scale, x0 = cx - w / 2, y0 = cy - 7 * scale / 2;
    for (int i = 0; i < n; i++)
        for (unsigned f = 0; f < sizeof(font) / sizeof(font[0]); f++) {
            if (font[f].c != s[i]) continue;
            for (int r = 0; r < 7; r++)
                for (int b = 0; b < 5; b++)
                    if (font[f].r[r] & (16 >> b))
                        for (int dy = 0; dy < scale; dy++)
                            for (int dx = 0; dx < scale; dx++)
                                put(x0 + i * 6 * scale + b * scale + dx, y0 + r * scale + dy, c, 255);
        }
}

static void outline(const button_t *b, int on)
{
    uint32_t c = on ? 0xffd9ccff : 0xffffffff;
    int a = on ? 230 : 110;
    if (b->round) {
        int cx = b->x + b->w / 2, cy = b->y + b->h / 2, r = b->w / 2;
        for (int y = -r; y <= r; y++)
            for (int x = -r; x <= r; x++) {
                int d = x * x + y * y;
                if (d <= r * r && d >= (r - 3) * (r - 3)) put(cx + x, cy + y, c, a);
                else if (on && d < r * r) put(cx + x, cy + y, 0xff7c4dff, 60);
            }
    } else {
        for (int x = b->x; x < b->x + b->w; x++)
            for (int t = 0; t < 2; t++) { put(x, b->y + t, c, a); put(x, b->y + b->h - 1 - t, c, a); }
        for (int y = b->y; y < b->y + b->h; y++)
            for (int t = 0; t < 2; t++) { put(b->x + t, y, c, a); put(b->x + b->w - 1 - t, y, c, a); }
    }
    char l[8];
    if (b == &btn[B_WPN]) snprintf(l, sizeof(l), "WPN%d", weapon);
    else if (b == &btn[B_UP]) snprintf(l, sizeof(l), "^");
    else snprintf(l, sizeof(l), "%s", b->label);
    if (b == &btn[B_UP] || b == &btn[B_DOWN]) {
        /* a triangle for forward / back */
        int cx = b->x + b->w / 2, cy = b->y + b->h / 2, up = b == &btn[B_UP];
        for (int i = 0; i < 24; i++)
            for (int x = -i; x <= i; x++) put(cx + x, cy + (up ? i - 12 : 12 - i), c, a);
        return;
    }
    text(b->x + b->w / 2, b->y + b->h / 2, l, 3, 0xffffffff);
}

/* --------------------------------------------------------------- touch --- */

static int hit(int x, int y)
{
    for (int i = 0; i < NB; i++) {
        const button_t *b = &btn[i];
        if (b->round) {
            int cx = b->x + b->w / 2, cy = b->y + b->h / 2, r = b->w / 2 + 16;
            if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r) return i;
        } else if (x >= b->x - 8 && x < b->x + b->w + 8 && y >= b->y - 8 && y < b->y + b->h + 8) {
            return i;
        }
    }
    return -1;
}

static void press(int i, int on)
{
    if (i == B_WPN) {
        if (on) { weapon = weapon % 7 + 1; push(1, '0' + weapon); push(0, '0' + weapon); }
        return;
    }
    if (i == B_RUN) {
        if (on) { run_on = !run_on; push(run_on, KEY_RSHIFT); }
        return;
    }
    push(on, btn[i].key);
}

static void recompute(void)
{
    int want[NB] = {0};
    for (int s = 0; s < MAXT; s++) {
        if (!tdown[s]) continue;
        /* a finger keeps the button it landed on; sliding across the D-pad
         * moves between its arrows */
        int b = hit(tx[s], ty[s]);
        if (b >= 0 && b <= B_RIGHT && tbtn[s] >= 0 && tbtn[s] <= B_RIGHT) tbtn[s] = b;
        if (tbtn[s] < 0) tbtn[s] = b;
        if (tbtn[s] >= 0) want[tbtn[s]] = 1;
    }
    for (int i = 0; i < NB; i++)
        if (want[i] != held[i]) { held[i] = want[i]; press(i, want[i]); }
}

static int scale_x(int v) { return maxx > minx ? (v - minx) * (SW - 1) / (maxx - minx) : 0; }
static int scale_y(int v) { return maxy > miny ? (v - miny) * (SH - 1) / (maxy - miny) : 0; }

static void poll_touch(void)
{
    struct input_event ev[64];
    if (tfd < 0) return;
    for (;;) {
        ssize_t r = read(tfd, ev, sizeof(ev));
        if (r <= 0) break;
        for (size_t i = 0; i < (size_t)r / sizeof(ev[0]); i++) {
            struct input_event *e = &ev[i];
            if (e->type == EV_ABS) {
                if (e->code == ABS_MT_SLOT) slot = e->value >= 0 && e->value < MAXT ? e->value : 0;
                else if (e->code == ABS_MT_TRACKING_ID) { tdown[slot] = e->value >= 0; if (!tdown[slot]) tbtn[slot] = -1; }
                else if (e->code == ABS_MT_POSITION_X) tx[slot] = scale_x(e->value);
                else if (e->code == ABS_MT_POSITION_Y) ty[slot] = scale_y(e->value);
            } else if (e->type == EV_SYN && e->code == SYN_REPORT) {
                recompute();
            }
        }
    }
}

static void open_touch(void)
{
    DIR *d = opendir("/dev/input");
    struct dirent *e;
    while (d && (e = readdir(d)) && tfd < 0) {
        if (strncmp(e->d_name, "event", 5)) continue;
        char p[300];
        snprintf(p, sizeof(p), "/dev/input/%s", e->d_name);
        int fd = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        struct input_absinfo ax, ay;
        if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ax) == 0 && ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ay) == 0 &&
            ax.maximum > ax.minimum && ay.maximum > ay.minimum) {
            tfd = fd;
            minx = ax.minimum; maxx = ax.maximum; miny = ay.minimum; maxy = ay.maximum;
            ioctl(fd, EVIOCGRAB, (void *)1);
            printf("doom: touch %s, x %d..%d y %d..%d\n", p, minx, maxx, miny, maxy);
        } else {
            close(fd);
        }
    }
    if (d) closedir(d);
    for (int s = 0; s < MAXT; s++) tbtn[s] = -1;
}

/* --------------------------------------------------------- the screen --- */

static void restore(void)
{
    if (fbmem) memset(fbmem, 0, (size_t)fbstride * fbh);
    if (vtfd >= 0) ioctl(vtfd, KDSETMODE, KD_TEXT);
}

static void on_signal(int s)
{
    restore();
    _exit(0);
}

void DG_Init(void)
{
    int fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    if (fd < 0 || ioctl(fd, FBIOGET_VSCREENINFO, &v) || ioctl(fd, FBIOGET_FSCREENINFO, &f) || v.bits_per_pixel != 32 ||
        v.xres < SW || v.yres < SH) {
        fprintf(stderr, "doom: needs a 32 bpp framebuffer of at least %dx%d at /dev/fb0\n", SW, SH);
        exit(1);
    }
    fbw = v.xres; fbh = v.yres; fbstride = f.line_length;
    fbmem = mmap(NULL, (size_t)fbstride * fbh, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (fbmem == MAP_FAILED) { perror("doom: mmap"); exit(1); }
    /* the console off the screen, if this has one (from the console) */
    vtfd = open("/dev/tty0", O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (vtfd >= 0) ioctl(vtfd, KDSETMODE, KD_GRAPHICS);
    atexit(restore);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGHUP, on_signal);
    memset(fbmem, 0, (size_t)fbstride * fbh);
    for (int x = 0; x < SW; x++) xmap[x] = x * DOOMGENERIC_RESX / SW;
    open_touch();
}

void DG_DrawFrame(void)
{
    poll_touch();
    /* the picture, each row from its source row; the bands dark; every
     * button over both; then the whole frame out */
    for (int y = 0; y < PH; y++) {
        const uint32_t *src = (const uint32_t *)DG_ScreenBuffer + (size_t)(y * DOOMGENERIC_RESY / PH) * DOOMGENERIC_RESX;
        uint32_t *dst = frame + (size_t)(TOP + y) * SW;
        for (int x = 0; x < SW; x++) dst[x] = src[xmap[x]];
    }
    memset(frame, 0, (size_t)TOP * SW * 4);
    memset(frame + (size_t)(TOP + PH) * SW, 0, (size_t)(SH - TOP - PH) * SW * 4);
    for (int i = 0; i < NB; i++) outline(&btn[i], held[i] || (i == B_RUN && run_on));
    for (int y = 0; y < SH; y++) memcpy(fbmem + (size_t)y * fbstride, frame + (size_t)y * SW, SW * 4);
}

void DG_SleepMs(uint32_t ms) { usleep(ms * 1000); }

uint32_t DG_GetTicksMs(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

void DG_SetWindowTitle(const char *title) { (void)title; }

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    doomgeneric_Create(argc, argv);
    for (;;) doomgeneric_Tick();
    return 0;
}

/*
 * The Home button's gestures (hal/keys.h).  Three presses is the way out --
 * of an app, then of the UI -- the same gesture the iPad mini's task-killer
 * answers to, so it is one the hands already know.
 */
#include "hal/keys.h"

#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define BITS_PER_LONG (sizeof(long) * 8)
#define NLONGS(n) (((n) + BITS_PER_LONG - 1) / BITS_PER_LONG)
static int test_bit(const unsigned long *b, int n) { return (b[n / BITS_PER_LONG] >> (n % BITS_PER_LONG)) & 1; }

int keys_open(keys_t *k)
{
    memset(k, 0, sizeof(*k));
    k->fd = -1;
    DIR *d = opendir("/dev/input");
    struct dirent *e;
    while (d && (e = readdir(d))) {
        if (strncmp(e->d_name, "event", 5)) continue;
        char p[300];
        snprintf(p, sizeof(p), "/dev/input/%s", e->d_name);
        int fd = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        unsigned long key[NLONGS(KEY_CNT)] = {0};
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key)), key);
        int code = test_bit(key, KEY_HOMEPAGE) ? KEY_HOMEPAGE : test_bit(key, KEY_HOME) ? KEY_HOME : 0;
        /* not a keyboard that happens to have Home: fbkeyboard's uinput one
         * has KEY_HOME, and has KEY_A as well */
        if (code && !test_bit(key, KEY_A)) {
            k->fd = fd;
            k->home_code = code;
            ioctl(fd, EVIOCGNAME(sizeof(k->name) - 1), k->name);
            int clk = 1; /* CLOCK_MONOTONIC */
            ioctl(fd, EVIOCSCLOCKID, &clk);
            break;
        }
        close(fd);
    }
    if (d) closedir(d);
    return k->fd >= 0 ? 0 : -1;
}

void keys_close(keys_t *k)
{
    if (k->fd >= 0) close(k->fd);
    k->fd = -1;
}

void keys_read(keys_t *k, uint64_t now_us)
{
    struct input_event ev[32];
    if (k->fd < 0) return;
    for (;;) {
        ssize_t r = read(k->fd, ev, sizeof(ev));
        if (r <= 0) break;
        for (size_t i = 0; i < (size_t)r / sizeof(ev[0]); i++)
            if (ev[i].type == EV_KEY && ev[i].code == k->home_code && ev[i].value != 2)
                keys_home(k, ev[i].value == 1, now_us);
    }
}

/*
 * A press starts or continues a gesture; the gesture is decided once Home
 * has stayed up HOME_GAP_MS (one or two presses), at the third press
 * (three: at once, it is the way out), or once the first press has been
 * held HOME_LONG_MS.
 */
void keys_home(keys_t *k, bool down, uint64_t now_us)
{
    if (down == k->down) return;
    k->down = down;
    if (down) {
        if (k->taps && now_us - k->up_us > HOME_GAP_MS * 1000u) k->taps = 0;
        k->taps++;
        k->down_us = now_us;
        k->swallow = false;
    } else {
        k->up_us = now_us;
        if (k->swallow) { k->taps = 0; k->swallow = false; }
    }
}

home_action_t keys_tick(keys_t *k, uint64_t now_us)
{
    if (!k->taps) return HOME_NONE;
    if (k->down) {
        if (k->swallow) return HOME_NONE;
        if (k->taps >= 3) { k->swallow = true; return HOME_TRIPLE; }
        if (k->taps == 1 && now_us - k->down_us >= HOME_LONG_MS * 1000u) { k->swallow = true; return HOME_LONG; }
        return HOME_NONE;
    }
    if (now_us - k->up_us < HOME_GAP_MS * 1000u) return HOME_NONE;
    int n = k->taps;
    k->taps = 0;
    return n == 1 ? HOME_SINGLE : n == 2 ? HOME_DOUBLE : HOME_NONE;
}

int keys_timeout_ms(const keys_t *k, uint64_t now_us)
{
    if (!k->taps || k->swallow) return -1;
    uint64_t due;
    if (k->down) {
        if (k->taps >= 3) return 0;
        if (k->taps != 1) return -1;           /* the second press, held: waits for its release */
        due = k->down_us + HOME_LONG_MS * 1000u;
    } else {
        due = k->up_us + HOME_GAP_MS * 1000u;
    }
    return due <= now_us ? 0 : (int)((due - now_us + 999) / 1000);
}

const char *home_action_name(home_action_t a)
{
    static const char *const n[] = {"none", "single", "double", "triple", "long"};
    return a <= HOME_LONG ? n[a] : "?";
}

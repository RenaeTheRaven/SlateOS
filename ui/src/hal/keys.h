/*
 * The Home button: one press, two, three, or held.
 *
 * On the iPad, p105-keys owns the buttons (it grabs gpio-keys, so no other
 * program -- a game included -- can take them) and passes Home on to the UI
 * as "home 1" / "home 0" lines on the control FIFO (ctl.c).  Without
 * p105-keys, the UI reads the evdev device itself.  Both feed the same
 * recogniser here.
 */
#ifndef CASCADIA_HAL_KEYS_H
#define CASCADIA_HAL_KEYS_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { HOME_NONE, HOME_SINGLE, HOME_DOUBLE, HOME_TRIPLE, HOME_LONG } home_action_t;

#define HOME_GAP_MS 350     /* a press within this of the last release: the same gesture */
#define HOME_LONG_MS 600    /* held this long: a long press (p105-keys' rotation lock is 800) */

typedef struct {
    int fd;
    char name[128];
    int home_code;
    /* the recogniser */
    bool down, swallow;     /* swallow: this press already acted (long, triple) */
    int taps;
    uint64_t down_us, up_us;
} keys_t;

/* The first device with KEY_HOMEPAGE (the iPad's Home) or KEY_HOME.  -1 if
 * there is none (the FIFO still works). */
int keys_open(keys_t *k);
void keys_close(keys_t *k);
/* read the evdev device (nothing arrives while p105-keys has it grabbed) */
void keys_read(keys_t *k, uint64_t now_us);
/* Home went down (true) or up, from whichever source */
void keys_home(keys_t *k, bool down, uint64_t now_us);
/* the gesture that is complete by now, once */
home_action_t keys_tick(keys_t *k, uint64_t now_us);
/* ms until keys_tick() may have something, -1 if nothing is pending */
int keys_timeout_ms(const keys_t *k, uint64_t now_us);
const char *home_action_name(home_action_t a);

#endif

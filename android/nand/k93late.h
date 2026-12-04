/* k93late.h -- forced into every K93 flash tool (build.sh: -include), and
 * what build.sh's copy of the port's ppn.c calls instead of comparing the
 * wall clock with a limit.
 *
 * The port's waits are "poll the register; if 100 ms have gone by, fail".
 * A process that is taken off the CPU between the poll and the look at the
 * clock for longer than the limit fails although the flash answered: on
 * 2026-12-03 that happened once, while Android was starting beside a long
 * read ("timeout: FMI+0x1c = 0x0000008c": bits 0x18, the ones it waited for,
 * are set in the value it printed).  So time in which this process was not
 * polling does not count: a gap of more than 20 ms between two polls of one
 * wait moves the start of the wait by that gap.
 *
 * And no tool here calls ppn_recover() after a failed read any more.  It
 * pulses the controller's reset in the power manager; the one time it ran on
 * this iPad (after that false timeout) the tablet reset into iOS seconds
 * later.  That it was the cause is not proven; that it is not needed is:
 * ppn_read_page() ends every read, failed or not, by putting the controller
 * back, so the tools read the page again and give up after three failures.
 */
#ifndef K93LATE_H
#define K93LATE_H
#include <stdint.h>
#include <time.h>

static inline int k93_late(uint64_t *t0, uint64_t limit)
{
    static uint64_t last;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);        /* the clock of ppn.c's now_us() */
    uint64_t n = ts.tv_sec * 1000000ull + ts.tv_nsec / 1000;
    uint64_t since = last > *t0 ? last : *t0;   /* the previous poll of this wait */
    if (n - since > 20000)
        *t0 += n - since;
    last = n;
    return n - *t0 > limit;
}

#define K93_READ_TRIES 3
#endif

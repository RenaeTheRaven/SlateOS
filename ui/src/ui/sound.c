/*
 * Sound through alsa-utils: amixer's Master control (as a percentage, so any
 * card's range works) and aplay for the chime.  In the background, so the
 * screen never waits for either.
 */
#include "sys/proc.h"
#include "ui/ui.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHIME "/tmp/cascadia-chime.wav"

static int volume = -1;
static bool busy;
static int pending = -1;

static void got_volume(int status, const char *out, void *user)
{
    busy = false;
    const char *p = strchr(out, '[');
    if (status == 0) {
        while (p) {
            int v;
            if (sscanf(p, "[%d%%]", &v) == 1) { volume = v; break; }
            p = strchr(p + 1, '[');
        }
    }
    if (pending >= 0) {
        int v = pending;
        pending = -1;
        sound_volume_set(v);
    }
}

void sound_refresh(void)
{
    if (busy) return;
    if (proc_run("amixer sget Master 2>&1", got_volume, NULL) == 0) busy = true;
}

int sound_volume_get(void) { return volume; }

void sound_volume_set(int pct)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    if (busy) { pending = pct; return; }
    char cmd[96];
    /* sset, then sget: the value read back is what the card took */
    snprintf(cmd, sizeof(cmd), "amixer -q sset Master %d%% 2>&1; amixer sget Master 2>&1", pct);
    if (proc_run(cmd, got_volume, NULL) == 0) {
        busy = true;
        volume = pct;
    }
}

static void put16(FILE *f, uint16_t v) { fputc(v & 0xff, f); fputc(v >> 8, f); }
static void put32(FILE *f, uint32_t v) { put16(f, v & 0xffff); put16(f, v >> 16); }

/* Two soft notes, made here: 48 kHz, 16-bit stereo, 0.6 s. */
static int make_chime(void)
{
    const int rate = 48000, n = rate * 6 / 10;
    FILE *f = fopen(CHIME, "wb");
    if (!f) return -1;
    fwrite("RIFF", 1, 4, f); put32(f, 36 + n * 4); fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16); put16(f, 1); put16(f, 2); put32(f, rate); put32(f, rate * 4); put16(f, 4); put16(f, 16);
    fwrite("data", 1, 4, f); put32(f, n * 4);
    for (int i = 0; i < n; i++) {
        double t = (double)i / rate, s = 0;
        /* E6 then A6, each with a quick attack and an exponential tail */
        if (t >= 0) s += sin(2 * M_PI * 1318.5 * t) * exp(-t * 9) * fmin(1, t * 400);
        if (t >= 0.12) { double u = t - 0.12; s += sin(2 * M_PI * 1760.0 * u) * exp(-u * 7) * fmin(1, u * 400); }
        int16_t v = (int16_t)(s * 0.32 * 32767);
        put16(f, (uint16_t)v); put16(f, (uint16_t)v);
    }
    return fclose(f);
}

void sound_play_chime(void)
{
    static bool made;
    if (!made) made = make_chime() == 0;
    if (made) proc_run("aplay -q " CHIME " 2>&1", NULL, NULL);
}

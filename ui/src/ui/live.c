/*
 * Weather: weather.c.
 *
 * Music: WAV files in /root/Music (and /usr/share/cascadia/music), played
 * with aplay, one after the other.
 */
#include "ui/live.h"

#include "sys/proc.h"

#include <ctype.h>
#include <dirent.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "lvgl.h"


music_t music = {.playing = -1};
static int music_pid;
/* each play is one generation: a track that ends after another was started
 * must not touch the new one's state */
static unsigned music_gen;

/* -------------------------------------------------------------- music --- */

static void add_dir(const char *dir)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    while (d && (e = readdir(d)) && music.n < MUSIC_MAX) {
        size_t len = strlen(e->d_name);
        if (len < 5 || strcasecmp(e->d_name + len - 4, ".wav")) continue;
        snprintf(music.path[music.n], sizeof(music.path[0]), "%s/%s", dir, e->d_name);
        snprintf(music.title[music.n], sizeof(music.title[0]), "%.*s", (int)(len - 4), e->d_name);
        for (char *c = music.title[music.n]; *c; c++) if (*c == '_') *c = ' ';
        music.n++;
    }
    if (d) closedir(d);
}

void music_scan(void)
{
    if (music.playing >= 0) return;   /* indexes would move under it */
    music.n = 0;
    add_dir("/root/Music");
    add_dir("/usr/share/cascadia/music");
    music.seq++;
}

static void play_done(int status, const char *out, void *user)
{
    unsigned gen = (unsigned)(uintptr_t)user;
    if (gen != music_gen) return;           /* an older track, stopped */
    music_pid = 0;
    int i = music.playing;
    /* the next one, until the end of the list */
    if (status == 0 && i >= 0 && i + 1 < music.n) { music_play(i + 1); return; }
    music.playing = -1;
    music.seq++;
}

void music_stop(void)
{
    music_gen++;
    if (music_pid > 0) kill(-music_pid, SIGTERM);
    music_pid = 0;
    music.playing = -1;
    music.seq++;
}

void music_play(int i)
{
    if (i < 0 || i >= music.n) return;
    if (music_pid > 0) music_stop();
    char q[400], cmd[440];
    /* single-quoted for the shell */
    int n = 0;
    q[n++] = '\'';
    for (const char *p = music.path[i]; *p && n < (int)sizeof(q) - 6; p++) {
        if (*p == '\'') { memcpy(q + n, "'\\''", 4); n += 4; } else q[n++] = *p;
    }
    q[n++] = '\'';
    q[n] = 0;
    snprintf(cmd, sizeof(cmd), "exec aplay -q %s", q);
    int pid;
    unsigned gen = ++music_gen;
    if (proc_run_pid(cmd, play_done, (void *)(uintptr_t)gen, &pid) == 0) {
        music_pid = pid;
        music.playing = i;
    }
    music.seq++;
}

/* ---------------------------------------------------------------- init --- */

void live_init(void)
{
    weather_init();
    music_scan();
}

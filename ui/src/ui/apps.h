/*
 * Applications: the built-in screens and the ones installed later, each
 * described by a manifest (one *.app file, key=value lines):
 *
 *   /usr/share/cascadia/apps/NAME.app    shipped with the image
 *   /etc/cascadia-ui/apps/NAME.app       added on the device
 *
 *   name=Terminal
 *   icon=terminal            a Lucide icon name (scripts/make-assets.py's list)
 *   color=#0050ef
 *   exec=/usr/bin/some-fb-program --flag
 *   sizes=small,medium,wide  the tile sizes it may take (default small,medium)
 *   fullscreen=yes           the UI steps aside while it runs (default yes)
 *   type=game                app (the default) or game: games are in the Games
 *                            library, not in All apps
 *   type=web, web=/path/app.conf   a web app (docs/WEB.md): no program of its own
 *   cover=/path/cover.ppm    a game's cover art (P6 PPM, any size, 16:10 looks
 *                            best); slate-pkg makes it absolute
 *
 * Every one of them runs as the user slate, never root, with its own
 * writable folder in $SLATE_DATA (sys/proc.h, docs/SECURITY.md).
 *
 * A fullscreen app gets the framebuffer and the touchscreen to itself; the
 * UI stops drawing and comes back when it exits -- or when Home is pressed,
 * which ends it (hal/keys.h, home.c).
 */
#ifndef CASCADIA_UI_APPS_H
#define CASCADIA_UI_APPS_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { TS_SMALL, TS_MEDIUM, TS_WIDE, TS_LARGE, TS_COUNT } tsize_t;
#define TS_BIT(s) (1u << (s))

typedef enum { LIVE_NONE, LIVE_CLOCK, LIVE_CALENDAR, LIVE_WEATHER, LIVE_MUSIC, LIVE_AURA, LIVE_STORE } live_t;

typedef struct {
    char id[32];
    char name[48];
    char icon[24];          /* a Lucide icon name */
    uint32_t color;
    live_t live;
    unsigned sizes;         /* TS_BIT()s */
    tsize_t def_size;
    void (*open)(void);     /* a built-in screen */
    char exec[256];         /* an installed program */
    bool fullscreen;
    bool installed;         /* by the Store (/usr/local/slate/apps) */
    char version[16];
    bool game;              /* type=game */
    char web[200];          /* type=web: its app.conf (slate-web-session runs it) */
    char cover[160];        /* a game's cover art (PPM), or "" */
} capp_t;

void apps_init(void);
/* again, after the Store installed or removed one */
void apps_reload(void);
int apps_count(void);
capp_t *apps_get(int i);            /* by name, for the drawer */
capp_t *apps_find(const char *id);
void apps_launch(capp_t *a);
/* an installed fullscreen app is running (the UI is stepped aside) */
bool apps_external_running(void);
void apps_external_stop(void);      /* Home while one runs */
/* the ones opened lately, newest first (home.c's Recent apps) */
int apps_recent(capp_t **out, int max);
void apps_recent_clear(void);
int apps_count_games(void);
const char *tsize_name(tsize_t s);
bool tsize_parse(const char *s, tsize_t *out);

#endif

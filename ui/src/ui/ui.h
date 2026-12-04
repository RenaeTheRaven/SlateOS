/* The screens. */
#ifndef CASCADIA_UI_H
#define CASCADIA_UI_H

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

void ui_create(void);
void ui_demo_step(void);              /* SIGUSR1, demo mode: scroll Start */
void ui_fade_in(void);                /* after the boot splash: from black */

/* start.c: the home screen */
void ui_show_start(void);
bool start_is_pinned(const char *id);
void start_pin(const char *id);
void start_unpin(const char *id);
void start_reset(void);
void start_set_editing(bool on);
void start_apps_changed(void);       /* the app table was reloaded */

/* the other screens, each made the first time it is opened, and kept */
void ui_show_drawer(void);
void ui_show_settings(void);
void ui_show_sysinfo(void);
void ui_show_wifi(void);
void ui_show_calibration(void);
void ui_show_touch_test(void);
void ui_show_clock(void);
void ui_show_calendar(void);
void ui_show_weather(void);
void weather_ui_search(const char *q);   /* ctl.c, for tests */
void weather_ui_pick(int i);
void ui_show_music(void);
void ui_show_aura(void);
void aura_ui_ask(const char *text);   /* ctl.c: a typed request, for tests */
void aura_ui_listen(void);            /* ctl.c: as the mic button */
void aura_voice_load(void);
void aura_voice_set(bool on, int volume);
bool aura_voice_on(void);
int aura_voice_volume(void);
const char *aura_voice_note(void);    /* why the voice is off just now, or "" */
bool aura_voice_cloud(void);          /* ElevenLabs set up (aura-cloud and its keys) */
void ui_show_store(void);
void ui_show_store_app(const char *id);
void ui_show_store_games(void);       /* the Store, at Games */
void ui_show_files(void);
void ui_show_photos(void);
void ui_show_notes(void);
void ui_show_calculator(void);
/* home.c: the Home button, Recent apps, the Games library */
#include "hal/keys.h"
void ui_home_button(home_action_t a);
void ui_show_recents(void);
void ui_show_games(void);
void library_tabs(lv_obj_t *scr, bool games);   /* Apps | Games */
/* admin_ui.c: the administrator password (docs/SECURITY.md) */
typedef void (*admin_cb_t)(void *user);
void admin_require(const char *why, admin_cb_t ok, void *user);   /* ok() once authenticated */
bool admin_unlocked(void);
void admin_lock(void);                /* the privileged screen was closed */
void admin_change_password(void);     /* set, or change (asks for the current one) */
bool policy_admin_installs(void);
bool admin_ui_type(const char *text, bool enter);   /* ctl.c, for tests */     /* settings.c: Store changes need the administrator */
/* the confirmations */
void ui_confirm_exit(void);
void ui_power_menu(void);

/* notify.c: the bell's list */
void ui_notify(const char *icon, const char *title, const char *text);
int notify_unread(void);
void ui_show_notifications(void);
void notify_start(void);

/* misc.c */
void ui_toast(const char *text);      /* a line at the bottom, for 3 s */
int ui_screenshot(char *path, int len);
bool ppm_cover(const char *path, int w, int h, lv_image_dsc_t *d);   /* a cover, filled and cropped */
const lv_image_dsc_t *wallpaper_get(void);   /* the cached wallpaper, or NULL */   /* the framebuffer to /root/cascadia-NNN.ppm */

/* appearance.c: wallpaper and tiles (docs in the file) */
typedef enum { WP_DEFAULT, WP_BLACK, WP_IMAGE } wp_kind_t;
typedef enum { WM_FILL, WM_FIT, WM_CENTRE } wp_mode_t;
typedef struct {
    wp_kind_t kind;
    char path[200];         /* WP_IMAGE: the picture, in the library */
    wp_mode_t mode;
    int dim;                /* 0..80 % */
    int tile_opa;           /* 40..100 % */
    uint32_t tile_color;    /* 0: each app's own */
} appearance_t;
extern appearance_t appearance;
void appearance_init(void);
const lv_image_dsc_t *appearance_wallpaper(void);    /* NULL: black */
int appearance_tile_opa(void);                       /* 0..255 */
uint32_t appearance_tile_color(uint32_t app_color);
bool appearance_is_picture(const char *name);
uint8_t *appearance_decode(const char *path, const char *mode, int w, int h, char *why, int len);
void appearance_dim(uint8_t *dst, const uint8_t *src, int dim);   /* screen-sized buffers */
int appearance_apply(const appearance_t *a, const uint8_t *base, char *why, int len);
void appearance_set_tiles(int opa_pct, uint32_t color);
void appearance_reset(void);
int appearance_import(const char *src, char *out, int len);
int appearance_library(char names[][160], int max);
int appearance_download(const char *url, void (*done)(const char *path, const char *why));
int appearance_transfer_start(void);
void appearance_transfer_stop(void);
const char *appearance_transfer_pin(void);          /* NULL while off */
int appearance_transfer_port(void);
/* wallpaper_ui.c */
void ui_show_wallpaper(void);
bool wallpaper_ui_url(const char *url);              /* ctl.c, for tests */
void ui_wallpaper_preview(wp_kind_t kind, const char *path);   /* full screen, then Apply */
void start_appearance_changed(void);                 /* start.c: wallpaper, tiles again */

/* sound.c */
int sound_volume_get(void);           /* 0..100, -1 if unknown (cached) */
void sound_volume_set(int pct);
void sound_play_chime(void);
void sound_refresh(void);             /* reads the mixer in the background */

/* overlay.c: the performance figures in a corner */
void overlay_set(bool on);
bool overlay_on(void);

#endif

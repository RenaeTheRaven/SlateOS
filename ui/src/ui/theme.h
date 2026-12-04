/* Slate OS's look: dark only, pure black behind every app, violet accents,
 * one icon set (Lucide, outline), one type family (Montserrat). */
#ifndef CASCADIA_UI_THEME_H
#define CASCADIA_UI_THEME_H

#include "lvgl.h"

#define C_BG_TOP        0x000000
#define C_BG_BOTTOM     0x000000
#define C_SURFACE       0x0f0c19    /* a card */
#define C_SURFACE_2     0x0a0812    /* inside a card: a row, a field */
#define C_SURFACE_HI    0x1d1833    /* a quiet button */
#define C_BORDER        0x30285a    /* the thin violet outline of panels */
#define C_BORDER_HI     0x8b6cff    /* the chosen / focused outline */
#define C_TEXT          0xf4f1ff
#define C_MUTED         0xa7a2c6
#define C_DIM           0x6d688e
#define C_ACCENT        0x7c4dff    /* Slate violet */
#define C_ACCENT_2      0xa78bfa
#define C_TEAL          0x2fb8a8
#define C_VIOLET        0x9b6cff
#define C_AMBER         0xe0a030
#define C_ROSE          0xd9508f
#define C_GREEN         0x3fbf6a
#define C_RED           0xe5484d

#define R_TILE   12
#define R_SMALL  10
#define GAP      14
#define MARGIN   32

extern const lv_font_t *F_SMALL, *F_BODY, *F_LABEL, *F_TITLE, *F_HEAD, *F_BIG, *F_HUGE;

void theme_init(void);
/* A screen: pure black. */
lv_obj_t *theme_screen(void);
/* A plain container: no background, no border, no padding, no scrolling,
 * not clickable. */
lv_obj_t *box(lv_obj_t *parent);
lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text);
/* A Lucide icon by name (scripts/make-assets.py's list), 20, 28 or 44 px,
 * in a colour; NULL if there is no such icon. */
const lv_image_dsc_t *icon_dsc(const char *name, int size);
lv_obj_t *icon_img(lv_obj_t *parent, const char *name, int size, uint32_t color);
/* A rounded square of colour with an icon on it (lists, the drawer). */
lv_obj_t *icon(lv_obj_t *parent, const char *name, uint32_t color, int size);
/* A pill button with text (and an icon, or NULL); cb on click. */
lv_obj_t *pill_button(lv_obj_t *parent, const char *text, uint32_t color, lv_event_cb_t cb, void *user);
lv_obj_t *pill_icon_button(lv_obj_t *parent, const char *icon_name, const char *text, uint32_t color,
                           lv_event_cb_t cb, void *user);
/* A sub-screen's header: a round back button, the title, a breadcrumb (or
 * NULL); returns the content area, which scrolls. */
lv_obj_t *subscreen(lv_obj_t *scr, const char *title, lv_event_cb_t back_cb);
lv_obj_t *subscreen_crumb(lv_obj_t *scr, const char *title, const char *crumb, lv_event_cb_t back_cb);
/* Back from a screen that opens from several places: to the screen it was
 * opened from (remembered by screen_opened), else Start. */
void screen_opened(lv_obj_t **origin, lv_obj_t *self);
void screen_back(lv_obj_t *origin);
/* A card: near-black with a thin violet outline, with a heading. */
lv_obj_t *card(lv_obj_t *parent, const char *heading);
/* The Slate OS mark (28 or 40 px) and the mark with its wordmark. */
lv_obj_t *logo(lv_obj_t *parent, int size);
lv_obj_t *wordmark(lv_obj_t *parent);
/* Pressed: the outline lights up (no transforms: no layers). */
void make_pressable(lv_obj_t *obj);

#endif

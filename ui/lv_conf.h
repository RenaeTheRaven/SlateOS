/*
 * LVGL configuration for Cascadia UI (LVGL v9.2.2).
 *
 * Only what differs from LVGL's defaults is here; lv_conf_internal.h fills in
 * the rest.  Written for a software-rendered framebuffer on a small ARM tablet
 * (iPad 2: Cortex-A9 x2, 1024x768 XRGB8888), nothing GPU-specific.
 */
#ifndef LV_CONF_H
#define LV_CONF_H

/* 32-bit by default; the display's format is set at run time from the
 * framebuffer (XRGB8888 or RGB565), so both renderers stay compiled in. */
#define LV_COLOR_DEPTH 32

/* The C library's allocator: LVGL's own pool would be a fixed reservation,
 * and the point here is to use only what the screen needs. */
#define LV_USE_STDLIB_MALLOC    LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING    LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF   LV_STDLIB_CLIB

/* ~60 Hz when something moves; nothing at all when nothing does (main.c
 * sleeps in poll() until the next timer or a touch). */
#define LV_DEF_REFR_PERIOD  16
#define LV_DPI_DEF 132          /* the iPad 2's panel */

/* One draw unit: two (LV_OS_PTHREAD, one per A9 core) measured slower when
 * scrolling, 17.7 ms a frame against 15.9 (ui/scripts/bench.sh, 2026-12-01). */
#define LV_USE_OS   LV_OS_NONE

#define LV_DRAW_SW_SUPPORT_RGB565    1
#define LV_DRAW_SW_SUPPORT_XRGB8888  1
#define LV_DRAW_SW_SUPPORT_ARGB8888  1
#define LV_DRAW_SW_COMPLEX           1
#define LV_DRAW_SW_SHADOW_CACHE_SIZE 0
#define LV_DRAW_SW_CIRCLE_CACHE_SIZE 8
/* NEON blending on ARMv7 (the Makefile passes CASCADIA_NEON=1 for armhf) */
#if defined(CASCADIA_NEON) && CASCADIA_NEON
    #define LV_USE_DRAW_SW_ASM LV_DRAW_SW_ASM_NEON
#else
    #define LV_USE_DRAW_SW_ASM LV_DRAW_SW_ASM_NONE
#endif

#define LV_USE_LOG 1
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF 1

#define LV_USE_ASSERT_NULL   1
#define LV_USE_ASSERT_MALLOC 1

/* Fonts: Montserrat (OFL, shipped with LVGL) with LVGL's symbol set. */
#define LV_FONT_MONTSERRAT_12 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_MONTSERRAT_28 1
#define LV_FONT_MONTSERRAT_40 1
#define LV_FONT_MONTSERRAT_48 1
#define LV_FONT_DEFAULT &lv_font_montserrat_16

#define LV_USE_THEME_DEFAULT 1
#define LV_THEME_DEFAULT_DARK 1
#define LV_THEME_DEFAULT_TRANSITION_TIME 60

#define LV_USE_SYSMON 0
#define LV_USE_LINUX_FBDEV 0
#define LV_USE_EVDEV 0
#define LV_BUILD_EXAMPLES 0

/* Widgets nobody uses here: less code, less to load. */
#define LV_USE_CALENDAR   1   /* the Calendar app */
#define LV_USE_CANVAS     1
#define LV_USE_IMAGEBUTTON 0
#define LV_USE_LED        0
#define LV_USE_MENU       0
#define LV_USE_SPAN       0
#define LV_USE_SPINBOX    0
#define LV_USE_TABVIEW    0
#define LV_USE_TILEVIEW   0
#define LV_USE_WIN        0
#define LV_USE_ANIMIMG    0
#define LV_USE_LOTTIE     0

#endif /* LV_CONF_H */

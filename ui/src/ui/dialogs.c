/* Leaving: to the console (the UI exits, the session script gives the
 * console and fbkeyboard back), or the whole iPad, back to iOS. */
#include "app.h"
#include "sys/admin.h"
#include "sys/proc.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <stdio.h>
#include <sys/stat.h>
#include <time.h>

static lv_obj_t *dialog(const char *title, const char *text)
{
    lv_obj_t *m = lv_msgbox_create(NULL);
    lv_obj_set_width(m, 520);
    lv_obj_set_style_radius(m, R_TILE, 0);
    lv_obj_set_style_bg_color(m, lv_color_hex(C_SURFACE), 0);
    lv_obj_set_style_border_width(m, 1, 0);
    lv_obj_set_style_border_color(m, lv_color_hex(C_BORDER), 0);
    lv_obj_set_style_pad_all(m, 12, 0);
    lv_obj_t *t = lv_msgbox_add_title(m, title);
    lv_obj_set_style_text_font(t, F_LABEL, 0);
    lv_obj_t *x = lv_msgbox_add_text(m, text);
    lv_obj_set_style_text_font(x, F_BODY, 0);
    lv_obj_set_style_text_color(x, lv_color_hex(C_MUTED), 0);
    /* the theme's light backdrop and grey header do not belong here */
    lv_obj_t *bd = lv_obj_get_parent(m);
    lv_obj_set_style_bg_color(bd, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(bd, LV_OPA_50, 0);
    lv_obj_t *hd = lv_msgbox_get_header(m);
    lv_obj_set_style_bg_opa(hd, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_top(hd, 10, 0);
    return m;
}

static lv_obj_t *dlg_button(lv_obj_t *m, const char *text, uint32_t color, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_msgbox_add_footer_button(m, text);
    /* the footer exists from the first button on (NULL before it) */
    lv_obj_t *ft = lv_msgbox_get_footer(m);
    if (ft) {
        lv_obj_set_height(ft, LV_SIZE_CONTENT);
        lv_obj_set_style_pad_ver(ft, 12, 0);
        lv_obj_set_style_pad_column(ft, 12, 0);
        lv_obj_set_style_bg_opa(ft, LV_OPA_TRANSP, 0);
    }
    lv_obj_set_style_bg_color(b, lv_color_hex(color), 0);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_height(b, 50);
    lv_obj_set_style_pad_hor(b, 20, 0);
    lv_obj_set_style_text_font(b, F_BODY, 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, m);
    return b;
}

static void on_cancel(lv_event_t *e) { lv_msgbox_close(lv_event_get_user_data(e)); }
/* the console, once the administrator is known: a moment's token lets
 * slate-console-login straight in (docs/SECURITY.md) */
static void to_console(void *user)
{
    if (admin_is_set()) {
        mkdir(ADMIN_RUN, 0700);
        FILE *f = fopen(ADMIN_RUN "/console-unlock", "w");
        if (f) {
            struct timespec t;
            clock_gettime(CLOCK_BOOTTIME, &t);
            fprintf(f, "%ld\n", (long)t.tv_sec);
            fclose(f);
        }
    }
    app_quit("Exit to console");
}

static void on_exit(lv_event_t *e)
{
    lv_msgbox_close(lv_event_get_user_data(e));
    admin_require("Terminal", to_console, NULL);
}
static void on_ios(lv_event_t *e)
{
    lv_msgbox_close(lv_event_get_user_data(e));
    printf("cascadia-ui: restart to iOS requested\n");
    /* stage 2 (PID 1) arms the watchdog and stops everything: iOS boots */
    proc_run("reboot", NULL, NULL);
}
static void on_off(lv_event_t *e)
{
    lv_msgbox_close(lv_event_get_user_data(e));
    printf("cascadia-ui: power off requested\n");
    proc_run("poweroff", NULL, NULL);
}

void ui_confirm_exit(void)
{
    lv_obj_t *m = dialog("Exit to the console?",
                         "Slate OS closes and the text console (a root shell) comes back, with its on-screen "
                         "keyboard; it needs the administrator password. Start Slate OS again from it with: "
                         "cascadia-ui-session");
    dlg_button(m, "Cancel", C_SURFACE_HI, on_cancel);
    dlg_button(m, "Exit", C_ACCENT, on_exit);
}

void ui_power_menu(void)
{
    lv_obj_t *m = dialog("Power",
                         "Restart goes back to iOS (Linux runs from RAM: nothing of this session is kept). "
                         "Power off turns the iPad off; Hold starts it again, into iOS.");
    dlg_button(m, "Cancel", C_SURFACE_HI, on_cancel);
    dlg_button(m, "Restart to iOS", C_AMBER, on_ios);
    dlg_button(m, "Power off", C_RED, on_off);
}

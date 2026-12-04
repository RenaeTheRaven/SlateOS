/* The performance figures, small, in the bottom-right corner, on top of
 * every screen (LVGL's top layer). */
#include "app.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <stdio.h>

static lv_obj_t *lbl;
static lv_timer_t *timer;

static void refresh(lv_timer_t *t)
{
    char b[96];
    snprintf(b, sizeof(b), "%.0f fps  %.1f ms  %.1f MB  %d%% cpu  %.0f ms touch", app.m.fps, app.m.frame_ms_avg,
             app.self.rss_kb / 1024.0, app.self.cpu_pct, app.m.latency_ms_avg);
    lv_label_set_text(lbl, b);
}

void overlay_set(bool on)
{
    if (on && !lbl) {
        lbl = label(lv_layer_top(), F_SMALL, C_TEXT, "");
        lv_obj_set_style_bg_opa(lbl, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(lbl, lv_color_hex(0x000000), 0);
        lv_obj_set_style_pad_all(lbl, 6, 0);
        lv_obj_set_style_radius(lbl, 8, 0);
        lv_obj_align(lbl, LV_ALIGN_BOTTOM_RIGHT, -8, -4);
        timer = lv_timer_create(refresh, 1000, NULL);
        refresh(timer);
    } else if (!on && lbl) {
        lv_timer_delete(timer);
        lv_obj_delete(lbl);
        lbl = NULL;
        timer = NULL;
    }
}

bool overlay_on(void) { return lbl != NULL; }

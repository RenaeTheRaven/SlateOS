/*
 * Asking for the administrator password (sys/admin.h, docs/SECURITY.md).
 *
 * admin_require() runs what it is given once the administrator is known:
 * at once while unlocked, else after the password -- or, with none set
 * yet, after one has been made.  Unlocked lasts until admin_lock() (the
 * privileged screen was closed) or 5 minutes without a touch.  Entry is
 * masked; wrong answers wait longer each time (sys/admin.c).
 */
#include "app.h"
#include "sys/admin.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <stdio.h>
#include <string.h>

#define IDLE_MS (5 * 60 * 1000)

static bool unlocked;
static admin_cb_t pending;
static void *pending_user;
static char pending_why[96];

static lv_obj_t *dim, *kb, *ta1, *ta2, *ta0, *msg, *btn_ok;
static lv_timer_t *idle_timer, *wait_timer;
static enum { M_UNLOCK, M_CREATE, M_CHANGE } mode;

bool admin_unlocked(void) { return unlocked; }

void admin_lock(void)
{
    if (unlocked) printf("admin: locked\n");
    unlocked = false;
}

static void idle_check(lv_timer_t *t)
{
    if (unlocked && lv_display_get_inactive_time(NULL) > IDLE_MS) {
        printf("admin: 5 minutes without a touch\n");
        admin_lock();
    }
}

static void close_dialog(void)
{
    if (wait_timer) { lv_timer_delete(wait_timer); wait_timer = NULL; }
    if (kb) { lv_obj_delete(kb); kb = NULL; }
    if (dim) { lv_obj_delete(dim); dim = NULL; }
    ta0 = ta1 = ta2 = msg = btn_ok = NULL;
}

static void granted(void)
{
    unlocked = true;
    printf("admin: unlocked (%s)\n", pending_why);
    if (!idle_timer) idle_timer = lv_timer_create(idle_check, 10000, NULL);
    lv_display_trigger_activity(NULL);
    close_dialog();
    admin_cb_t cb = pending;
    pending = NULL;
    if (cb) cb(pending_user);
}

static void say(const char *s, uint32_t color)
{
    if (!msg) return;
    lv_label_set_text(msg, s);
    lv_obj_set_style_text_color(msg, lv_color_hex(color), 0);
}

static void wait_tick(lv_timer_t *t)
{
    int w = admin_wait_left();
    if (!msg) return;
    if (w > 0) {
        char b[80];
        snprintf(b, sizeof(b), "Too many wrong tries. Try again in %d s.", w);
        say(b, C_AMBER);
        lv_obj_add_state(btn_ok, LV_STATE_DISABLED);
    } else {
        say("", C_MUTED);
        lv_obj_remove_state(btn_ok, LV_STATE_DISABLED);
        lv_timer_delete(wait_timer);
        wait_timer = NULL;
    }
}

static void start_wait(void)
{
    if (!wait_timer) wait_timer = lv_timer_create(wait_tick, 1000, NULL);
    wait_tick(NULL);
}

static void submit(void)
{
    if (!dim || lv_obj_has_state(btn_ok, LV_STATE_DISABLED)) return;
    say("Checking...", C_MUTED);
    lv_refr_now(NULL);      /* Argon2 takes about a second: say so first */
    if (mode == M_UNLOCK || mode == M_CHANGE) {
        lv_obj_t *cur = mode == M_UNLOCK ? ta1 : ta0;
        int w = 0;
        admin_check_t r = admin_check(lv_textarea_get_text(cur), &w);
        lv_textarea_set_text(cur, "");
        if (r == ADMIN_WAIT) { start_wait(); return; }
        if (r == ADMIN_WRONG) {
            printf("admin: a wrong password\n");
            if (w > 0) start_wait(); else say("That is not the administrator password.", C_RED);
            return;
        }
        if (r != ADMIN_OK) { say("Could not check it.", C_RED); return; }
        if (mode == M_UNLOCK) { granted(); return; }
    }
    /* creating or changing: the two new ones */
    const char *a = lv_textarea_get_text(ta1), *b = lv_textarea_get_text(ta2);
    if (strcmp(a, b)) { say("The two passwords differ.", C_RED); lv_textarea_set_text(ta2, ""); return; }
    char why[96];
    if (admin_set(a, why, sizeof(why)) != 0) { say(why, C_RED); return; }
    printf("admin: password %s\n", mode == M_CREATE ? "created" : "changed");
    lv_textarea_set_text(ta1, "");
    lv_textarea_set_text(ta2, "");
    ui_toast(mode == M_CREATE ? "Administrator password created" : "Administrator password changed");
    granted();
}

static void on_ok(lv_event_t *e) { submit(); }
static void on_cancel(lv_event_t *e)
{
    pending = NULL;
    close_dialog();
}

static void on_focus(lv_event_t *e)
{
    if (kb) lv_keyboard_set_textarea(kb, lv_event_get_target_obj(e));
}

static void on_kb(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_CANCEL) { on_cancel(e); return; }
    /* Enter: the next field, or done */
    lv_obj_t *t = lv_keyboard_get_textarea(kb);
    lv_obj_t *next = t == ta0 ? ta1 : (t == ta1 && ta2) ? ta2 : NULL;
    if (next) { lv_obj_add_state(next, LV_STATE_FOCUSED); lv_obj_remove_state(t, LV_STATE_FOCUSED); lv_keyboard_set_textarea(kb, next); }
    else submit();
}

static lv_obj_t *field(lv_obj_t *parent, const char *placeholder)
{
    lv_obj_t *t = lv_textarea_create(parent);
    lv_textarea_set_one_line(t, true);
    lv_textarea_set_password_mode(t, true);
    lv_textarea_set_password_show_time(t, 600);
    lv_textarea_set_max_length(t, 128);
    lv_textarea_set_placeholder_text(t, placeholder);
    lv_obj_set_width(t, LV_PCT(100));
    lv_obj_set_style_radius(t, R_SMALL, 0);
    lv_obj_set_style_bg_color(t, lv_color_hex(C_SURFACE_HI), 0);
    lv_obj_set_style_border_color(t, lv_color_hex(C_BORDER), 0);
    lv_obj_set_style_border_color(t, lv_color_hex(C_BORDER_HI), LV_STATE_FOCUSED);
    lv_obj_set_style_text_color(t, lv_color_hex(C_TEXT), 0);
    lv_obj_add_event_cb(t, on_focus, LV_EVENT_FOCUSED, NULL);
    lv_obj_add_event_cb(t, on_focus, LV_EVENT_CLICKED, NULL);
    return t;
}

static void open_dialog(void)
{
    close_dialog();
    dim = box(lv_layer_top());
    lv_obj_set_size(dim, LV_PCT(100), LV_PCT(100));
    lv_obj_add_flag(dim, LV_OBJ_FLAG_CLICKABLE);    /* nothing behind it is touched */
    lv_obj_set_style_bg_opa(dim, LV_OPA_80, 0);
    lv_obj_set_style_bg_color(dim, lv_color_hex(0x000000), 0);

    lv_obj_t *c = card(dim, NULL);
    lv_obj_set_width(c, 560);
    lv_obj_align(c, LV_ALIGN_TOP_MID, 0, mode == M_CHANGE ? 12 : 36);
    lv_obj_set_style_pad_row(c, 10, 0);
    lv_obj_t *hd = box(c);
    lv_obj_set_size(hd, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_align(icon(hd, mode == M_UNLOCK ? "lock" : "key-round", C_ACCENT, 44), LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_align(label(hd, F_HEAD, C_TEXT, mode == M_UNLOCK ? "Administrator" : mode == M_CREATE ? "Create an administrator password" : "Change the password"),
                 LV_ALIGN_LEFT_MID, 58, 0);
    char b[320];
    if (mode == M_UNLOCK) snprintf(b, sizeof(b), "%s needs the administrator password.", pending_why);
    else if (mode == M_CREATE)
        snprintf(b, sizeof(b), "%s needs an administrator. Choose a password of %d characters or more: it also\n"
                               "signs in on the console. It is kept only as a salted hash.", pending_why[0] ? pending_why : "This", ADMIN_MIN_LEN);
    else snprintf(b, sizeof(b), "The current password, then the new one twice.");
    lv_obj_t *l = label(c, F_SMALL, C_MUTED, b);
    lv_obj_set_width(l, LV_PCT(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);

    if (mode == M_CHANGE) ta0 = field(c, "Current password");
    ta1 = field(c, mode == M_UNLOCK ? "Password" : "New password");
    if (mode != M_UNLOCK) ta2 = field(c, "The new password again");
    msg = label(c, F_SMALL, C_MUTED, "");

    lv_obj_t *row = box(c);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 10, 0);
    pill_button(row, "Cancel", C_SURFACE_HI, on_cancel, NULL);
    btn_ok = pill_icon_button(row, mode == M_UNLOCK ? "lock-open" : "circle-check", mode == M_UNLOCK ? "Unlock" : "Save",
                              C_ACCENT, on_ok, NULL);

    kb = lv_keyboard_create(lv_layer_top());
    lv_obj_set_size(kb, LV_PCT(100), 300);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_t *first = ta0 ? ta0 : ta1;
    lv_keyboard_set_textarea(kb, first);
    lv_obj_add_state(first, LV_STATE_FOCUSED);
    lv_obj_add_event_cb(kb, on_kb, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(kb, on_kb, LV_EVENT_CANCEL, NULL);
    if (mode != M_CREATE && admin_wait_left() > 0) start_wait();
}

void admin_require(const char *why, admin_cb_t ok, void *user)
{
    snprintf(pending_why, sizeof(pending_why), "%s", why);
    if (unlocked) {
        lv_display_trigger_activity(NULL);
        if (ok) ok(user);
        return;
    }
    pending = ok;
    pending_user = user;
    mode = admin_is_set() ? M_UNLOCK : M_CREATE;
    printf("admin: asked for (%s)\n", why);
    open_dialog();
}

void admin_change_password(void)
{
    pending = NULL;
    snprintf(pending_why, sizeof(pending_why), "Changing the password");
    mode = admin_is_set() ? M_CHANGE : M_CREATE;
    open_dialog();
}

/* ctl.c's "type": text into the dialog's focused field, Enter if asked */
bool admin_ui_type(const char *text, bool enter)
{
    if (!kb) return false;
    lv_obj_t *t = lv_keyboard_get_textarea(kb);
    if (t && text[0]) lv_textarea_add_text(t, text);
    if (enter) lv_obj_send_event(kb, LV_EVENT_READY, NULL);
    return true;
}

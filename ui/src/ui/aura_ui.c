/*
 * AURA's screen (aura.h): pure black, an orb in the middle that breathes
 * when idle, follows the microphone while listening, turns while thinking
 * and pulses while speaking; what was heard, what AURA answers, a few
 * suggestions, and a text field -- typing always works, the microphone
 * when there is one.
 *
 * The voice: AURA's five recorded lines (/usr/share/slate/aura/voice/NAME.wav,
 * made from assets/aura/NAME.mp3 at build time), played by aplay as slate, in
 * the background:
 *   welcome          the first time AURA opens
 *   listen           each time it starts to listen
 *   thinking         a request still going after 2 s
 *   offline          a request that needs the internet, without it
 *   admin_required   a request that needs the administrator
 * The microphone (aura-listen) starts only once AURA's voice has finished,
 * and AURA never speaks while it listens: it cannot hear itself.
 */
#include "ui/aura.h"

#include "app.h"
#include "sys/proc.h"
#include "ui/theme.h"
#include "ui/ui.h"

#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SHARE "/usr/share/slate/aura"
#define VOICE SHARE "/voice"
#define LISTEN_BIN "/usr/local/bin/aura-listen"
#define GRAMMAR "/run/aura/grammar.jsgf"
#define WELCOMED "/etc/cascadia-ui/aura.welcomed"

typedef enum { S_IDLE, S_LISTEN, S_THINK, S_SPEAK } state_t;

static lv_obj_t *scr, *orb_glow, *orb_mid, *orb_core, *orb_hi, *orb_arc, *status, *heard, *answer, *bar, *ta, *kb, *mic_btn;
static lv_timer_t *anim, *think_timer;
static state_t st = S_IDLE;
static double level, shown_level, phase;
static int play_pid, listen_pid;
static bool listen_after, pending;

/* ------------------------------------------------------------- voice --- */

static void set_state(state_t s);
static void start_listening(void);
static lv_obj_t *status_lbl_get(void);
static void listen_now(lv_timer_t *t);
static void submit(const char *text);
static void on_confirm(lv_event_t *e);
static lv_obj_t *confirm_btn;

static void stop_listening(void)
{
    if (listen_pid > 0) kill(-listen_pid, SIGTERM);
}

/* AURA's voice settings (Settings > AURA; no administrator needed) */
#define VOICE_CONF "/etc/cascadia-ui/aura-voice.conf"
#define CLOUD "/usr/local/bin/aura-cloud"
static bool voice_on = true;
static int voice_vol = 80;
static uint64_t voice_off_until;     /* ElevenLabs out of credits or away: text only until then */
static char voice_note[96];

void aura_voice_load(void)
{
    FILE *f = fopen(VOICE_CONF, "r");
    if (!f) return;
    char line[64];
    int v;
    while (fgets(line, sizeof(line), f)) {
        if (!strncmp(line, "voice=off", 9)) voice_on = false;
        else if (!strncmp(line, "voice=on", 8)) voice_on = true;
        else if (sscanf(line, "volume=%d", &v) == 1) voice_vol = v < 0 ? 0 : v > 100 ? 100 : v;
    }
    fclose(f);
}

void aura_voice_set(bool on, int vol)
{
    voice_on = on;
    voice_vol = vol;
    mkdir("/etc/cascadia-ui", 0755);
    FILE *f = fopen(VOICE_CONF, "w");
    if (f) { fprintf(f, "voice=%s\nvolume=%d\n", on ? "on" : "off", vol); fclose(f); }
}

bool aura_voice_on(void) { return voice_on; }
int aura_voice_volume(void) { return voice_vol; }
const char *aura_voice_note(void) { return voice_note; }
bool aura_voice_cloud(void) { return !access(CLOUD, X_OK) && !access("/etc/slate/aura/secrets", F_OK); }

/* each sound has a number: a sound stopped by the next one reports late,
 * and must not be taken for it */
static unsigned voice_gen;
#define CLOUD_BIT 0x80000000u

static void played(int status, const char *out, void *u)
{
    unsigned tag = (unsigned)(uintptr_t)u;
    if ((tag & ~CLOUD_BIT) != voice_gen) return;        /* an earlier sound, stopped */
    play_pid = 0;
    if (st == S_SPEAK) set_state(S_IDLE);
    if (tag & CLOUD_BIT) {
        /* 2: not set up; 3: not reachable; 4: out of credits or refused --
         * then text only, for a while, so a dead voice costs nothing */
        if (status == 4) {
            voice_off_until = app_now_us() + 30ull * 60 * 1000000;
            snprintf(voice_note, sizeof(voice_note), "Voice off for now: ElevenLabs refused (credits or key). Answers stay as text.");
        } else if (status == 2 || status == 3) {
            voice_off_until = app_now_us() + 60ull * 1000000;
            snprintf(voice_note, sizeof(voice_note), "Voice unavailable just now: answers stay as text.");
        } else voice_note[0] = 0;
        if (voice_note[0] && st != S_LISTEN) lv_label_set_text(status_lbl_get(), voice_note);
        printf("aura: spoke (%d)\n", status);
    }
    if (listen_after) {
        listen_after = false;
        /* the speaker's last sound gone before the microphone opens */
        lv_timer_t *t = lv_timer_create(listen_now, 300, NULL);
        lv_timer_set_repeat_count(t, 1);
    }
}

/* a sound through aura-cloud (AURA's volume) into aplay, as the user aura;
 * as slate with plain aplay when there is no aura (an older image) */
static int run_voice(const char *what, const char *arg)
{
    proc_cred_t c;
    char cmd[400];
    if (proc_aura_cred(&c) && !access(CLOUD, X_OK)) {
        snprintf(cmd, sizeof(cmd), "set -o pipefail; AURA_VOICE_VOL=%d " CLOUD " %s %s | aplay -q -t raw -f S16_LE -r 22050 -c 1",
                 voice_vol, what, arg);
    } else {
        if (strcmp(what, "play") || !proc_app_cred(&c)) return -1;
        snprintf(cmd, sizeof(cmd), "exec aplay -q %s", arg);
    }
    voice_gen = (voice_gen + 1) & ~CLOUD_BIT;
    return proc_run_as(cmd, &c, played, (void *)(uintptr_t)(voice_gen | (strcmp(what, "say") ? 0 : CLOUD_BIT)), &play_pid);
}

static void stop_voice(void)
{
    if (play_pid > 0) kill(-play_pid, SIGTERM);
    play_pid = 0;
}

/* one of AURA's lines, in the background; then, if asked, listen */
static void say(const char *name, bool then_listen)
{
    char path[128];
    snprintf(path, sizeof(path), VOICE "/%s.wav", name);
    if (access(path, R_OK) || !voice_on) {
        if (then_listen) start_listening();
        return;
    }
    stop_listening();       /* never both: AURA does not listen to itself */
    stop_voice();
    listen_after = then_listen;
    if (run_voice("play", path) == 0) {
        if (st != S_THINK) set_state(S_SPEAK);
    } else if (then_listen) {
        listen_after = false;
        start_listening();
    }
    printf("aura: voice %s\n", name);
}

/* an answer in AURA's own voice (ElevenLabs, cached), or nothing: the text
 * is on the screen either way */
static void speak(const char *text)
{
    if (!voice_on || !aura_voice_cloud() || app_now_us() < voice_off_until || !*text) return;
    proc_cred_t c;
    if (!proc_aura_cred(&c)) return;
    mkdir("/run/aura", 0755);
    FILE *f = fopen("/run/aura/say.new", "w");
    if (!f) return;
    fputs(text, f);
    fclose(f);
    if (chown("/run/aura/say.new", 0, c.gid) || chmod("/run/aura/say.new", 0640) || rename("/run/aura/say.new", "/run/aura/say.txt"))
        return;
    stop_listening();
    stop_voice();
    listen_after = false;
    if (run_voice("say", "/run/aura/say.txt") == 0) set_state(S_SPEAK);
}

static lv_obj_t *status_lbl_get(void) { return status; }

/* --------------------------------------------------------------- orb --- */

static void orb_circle(lv_obj_t *o, int d, int cx, int cy)
{
    lv_obj_set_size(o, d, d);
    lv_obj_set_pos(o, cx - d / 2, cy - d / 2);
}

#define CX 512
#define CY 250

static void animate(lv_timer_t *t)
{
    if (lv_screen_active() != scr) return;
    phase += 0.033;
    shown_level += (level - shown_level) * 0.35;
    double s;
    switch (st) {
    case S_LISTEN: s = 1.0 + shown_level * 0.30 + 0.02 * sin(phase * 6); break;
    case S_THINK: s = 0.94 + 0.04 * sin(phase * 3); break;
    case S_SPEAK: s = 1.0 + 0.07 * fabs(sin(phase * 7.5)); break;
    default: s = 1.0 + 0.025 * sin(phase * 1.6); break;
    }
    orb_circle(orb_core, (int)(168 * s), CX, CY);
    orb_circle(orb_mid, (int)(226 * (st == S_LISTEN ? 1 + shown_level * 0.4 : s)), CX, CY);
    orb_circle(orb_glow, (int)(296 * (st == S_IDLE ? 1 + 0.03 * sin(phase * 1.6 + 1) : s)), CX, CY);
    orb_circle(orb_hi, (int)(54 * s), CX - (int)(34 * s), CY - (int)(38 * s));
    lv_obj_set_style_bg_opa(orb_glow, (lv_opa_t)(st == S_LISTEN ? 40 + shown_level * 90 : st == S_SPEAK ? 70 : 34), 0);
    if (st == S_THINK) {
        lv_arc_set_rotation(orb_arc, (int)(phase * 240) % 360);
        lv_obj_remove_flag(orb_arc, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(orb_arc, LV_OBJ_FLAG_HIDDEN);
    }
}

static void set_state(state_t s)
{
    st = s;
    static const char *const words[] = {"Tap the orb, or type below", "Listening...", "Thinking...", ""};
    if (s != S_SPEAK || !lv_label_get_text(status)[0]) lv_label_set_text(status, words[s]);
    /* listening: cooler; speaking: warmer */
    uint32_t top = s == S_LISTEN ? 0x3fd0e0 : s == S_SPEAK ? 0xb06cff : 0x7c4dff;
    uint32_t bot = s == S_LISTEN ? 0x6a5cff : s == S_SPEAK ? 0x5b3fd6 : 0x2fb8a8;
    lv_obj_set_style_bg_color(orb_core, lv_color_hex(top), 0);
    lv_obj_set_style_bg_grad_color(orb_core, lv_color_hex(bot), 0);
    lv_obj_set_style_bg_color(orb_mid, lv_color_hex(s == S_LISTEN ? 0x2fa8c8 : 0x6a3fe0), 0);
    lv_obj_set_style_bg_color(orb_glow, lv_color_hex(s == S_LISTEN ? 0x1f8aa8 : 0x5a3fd6), 0);
    if (mic_btn) lv_obj_set_style_bg_color(mic_btn, lv_color_hex(s == S_LISTEN ? C_TEAL : C_ACCENT), 0);
}

/* ------------------------------------------------------------ requests --- */

static void on_reply(const aura_result_t *r)
{
    if (r->kind == AURA_PENDING) { pending = true; return; }
    pending = false;
    if (think_timer) { lv_timer_delete(think_timer); think_timer = NULL; }
    lv_label_set_text(answer, r->reply);
    /* a long answer in the smaller type, so it stays above the suggestions */
    lv_obj_set_style_text_font(answer, strlen(r->reply) > 140 ? F_LABEL : F_HEAD, 0);
    printf("aura: -> [%d] %s\n", (int)r->kind, r->reply);
    lv_label_set_text(status, "");
    set_state(S_IDLE);
    lv_label_set_text(status, "Tap the orb, or type below");
    if (r->kind == AURA_OFFLINE) say("offline", false);
    else if (r->kind == AURA_ADMIN) say("admin_required", false);
    else speak(r->reply);
}

static void still_thinking(lv_timer_t *t)
{
    think_timer = NULL;
    if (pending) say("thinking", false);
}

static void submit(const char *text)
{
    if (confirm_btn) lv_obj_add_flag(confirm_btn, LV_OBJ_FLAG_HIDDEN);
    while (*text == ' ') text++;
    if (!*text) return;
    char b[300];
    snprintf(b, sizeof(b), "\"%s\"", text);
    lv_label_set_text(heard, b);
    lv_label_set_text(answer, "");
    set_state(S_THINK);
    pending = true;
    if (think_timer) lv_timer_delete(think_timer);
    think_timer = lv_timer_create(still_thinking, 2000, NULL);
    lv_timer_set_repeat_count(think_timer, 1);
    lv_refr_now(NULL);
    aura_request(text, on_reply);
}

/* ---------------------------------------------------------- listening --- */

static bool mic_available(void)
{
    return !access("/dev/snd/pcmC0D0c", F_OK) && !access(LISTEN_BIN, X_OK) && !access(SHARE "/en-us/mdef", R_OK);
}

/* ------------------------------------------------- what was said --- */

#define REQ_WAV "/tmp/aura-request.wav"
static char req_wav[64], off_text[256];
static double off_conf;
static bool got_audio;

/* Whisper's well-known inventions on silence or noise */
static bool hallucination(const char *t)
{
    static const char *const h[] = {"thank you", "thanks for watching", "thank you for watching", "you", "bye",
                                    "subtitles by", "please subscribe", "so", "okay", "uh", "um"};
    char low[256];
    size_t o = 0;
    for (const char *p = t; *p && o < sizeof(low) - 1; p++)
        if (isalpha((unsigned char)*p) || *p == ' ') low[o++] = (char)tolower((unsigned char)*p);
    low[o] = 0;
    while (o && low[o - 1] == ' ') low[--o] = 0;
    const char *s0 = low;
    while (*s0 == ' ') s0++;
    for (unsigned i = 0; i < sizeof(h) / sizeof(h[0]); i++) if (!strcmp(s0, h[i])) return true;
    return false;
}

static int letters(const char *t)
{
    int n = 0;
    for (; *t; t++) n += isalpha((unsigned char)*t) != 0;
    return n;
}

static void not_caught(const char *why)
{
    printf("aura: rejected (%s)\n", why);
    set_state(S_IDLE);
    lv_label_set_text(status, "I didn't catch that. Tap the orb to say it again, or type.");
}

/* offline, PocketSphinx can only fit what it heard to AURA's commands: never
 * acted on as it stands -- shown, and done only if confirmed */
static char confirm_text[256];

static void on_confirm(lv_event_t *e)
{
    lv_obj_add_flag(confirm_btn, LV_OBJ_FLAG_HIDDEN);
    submit(confirm_text);
}

static void use_offline(void)
{
    if (!off_text[0]) { not_caught("nothing offline"); return; }
    printf("aura: offline guess \"%s\" (%.3f): asking\n", off_text, off_conf);
    snprintf(confirm_text, sizeof(confirm_text), "%s", off_text);
    set_state(S_IDLE);
    char b[320];
    snprintf(b, sizeof(b), "Offline, I'm not sure. Did you say \"%s\"?", off_text);
    lv_label_set_text(answer, b);
    lv_obj_set_style_text_font(answer, F_LABEL, 0);
    lv_label_set_text(status, "");
    lv_obj_remove_flag(confirm_btn, LV_OBJ_FLAG_HIDDEN);
}

static void whisper_done(int st, const char *out, void *u)
{
    unlink(req_wav);
    if (st != 0 || !out) {
        printf("aura: Whisper unavailable (%d): offline\n", st);
        use_offline();
        return;
    }
    char text[600] = "";
    double lp = -9, ns = 1;
    const char *p = strstr(out, "text\t");
    if (p) { p += 5; size_t l = strcspn(p, "\n"); snprintf(text, sizeof(text), "%.*s", (int)l, p); }
    if ((p = strstr(out, "logprob\t"))) lp = atof(p + 8);
    if ((p = strstr(out, "nospeech\t"))) ns = atof(p + 9);
    char *t = text;
    while (*t == ' ') t++;
    printf("aura: Whisper \"%s\" (logprob %.2f, no-speech %.2f)\n", t, lp, ns);
    if (letters(t) < 2) { not_caught("no words"); return; }
    if (hallucination(t)) { not_caught("a Whisper filler"); return; }
    if (lp < -1.0 || (ns > 0.6 && lp < -0.5)) { not_caught("unreliable"); return; }
    submit(t);
}

static void heard_line(const char *line, void *u)
{
    if (!strncmp(line, "level ", 6)) level = atoi(line + 6) / 100.0;
    else if (!strcmp(line, "speech")) lv_label_set_text(status, "Listening...");
    else if (!strncmp(line, "audio ", 6)) {
        double secs = 0, peak = 0;
        long clips = 0;
        sscanf(line + 6, "%63s %lf %lf %ld", req_wav, &secs, &peak, &clips);
        got_audio = true;
        printf("aura: heard %.1f s, peak %.1f dBFS, %ld clipped\n", secs, peak, clips);
    } else if (!strncmp(line, "offline ", 8)) {
        char *sp = strchr(line + 8, ' ');
        off_conf = atof(line + 8);
        snprintf(off_text, sizeof(off_text), "%s", sp ? sp + 1 : "");
    } else if (!strcmp(line, "none")) {
        got_audio = false;
    }
}

static void listen_done(int status_, const char *out, void *u)
{
    printf("aura: listener ended (%d)\n", status_);
    listen_pid = 0;
    level = 0;
    if (!got_audio) {
        if (st == S_LISTEN) { set_state(S_IDLE); lv_label_set_text(status, "I didn't hear anything. Tap the orb to try again."); }
        return;
    }
    got_audio = false;
    /* online: Whisper (Groq) through aura-cloud; offline, or if it fails: the guess */
    proc_cred_t c;
    if (aura_voice_cloud() && aura_online() && proc_aura_cred(&c)) {
        set_state(S_THINK);
        lv_label_set_text(status, "Understanding...");
        char cmd[160];
        snprintf(cmd, sizeof(cmd), "exec " CLOUD " hear %s", req_wav);
        if (proc_run_as(cmd, &c, whisper_done, NULL, NULL) == 0) return;
    }
    unlink(req_wav);
    use_offline();
}

static void listen_now(lv_timer_t *t) { start_listening(); }

static void listen_watchdog(lv_timer_t *t)
{
    int pid = (int)(intptr_t)lv_timer_get_user_data(t);
    if (listen_pid && listen_pid == pid) { printf("aura: the listener took too long: stopped\n"); stop_listening(); }
}

static void start_listening(void)
{
    if (listen_pid || play_pid || !mic_available() || lv_screen_active() != scr) {
        printf("aura: not listening (%s)\n", listen_pid ? "already" : play_pid ? "AURA is speaking" : !mic_available() ? "no microphone" : "not on screen");
        return;
    }
    proc_cred_t c;
    if (!proc_app_cred(&c)) return;
    mkdir("/run/aura", 0755);
    if (aura_write_grammar(GRAMMAR) != 0) return;
    chmod(GRAMMAR, 0644);
    unlink(REQ_WAV);
    got_audio = false;
    off_text[0] = 0;
    off_conf = 0;
    char cmd[300];
    snprintf(cmd, sizeof(cmd), "exec " LISTEN_BIN " " SHARE "/en-us " SHARE "/cmudict-en-us.dict " GRAMMAR " " REQ_WAV " 2>/dev/null");
    if (proc_run_lines_as(cmd, &c, heard_line, listen_done, NULL, &listen_pid) == 0) {
        printf("aura: listening (pid %d)\n", listen_pid);
        /* a watchdog besides its own alarm: 32 s and it is stopped */
        lv_timer_t *wd = lv_timer_create(listen_watchdog, 32000, (void *)(intptr_t)listen_pid);
        lv_timer_set_repeat_count(wd, 1);
        set_state(S_LISTEN);
        lv_label_set_text(status, "Listening...");
    }
}

/* activation: AURA's "listening" chime-line, then the microphone */
static void activate(void)
{
    if (st == S_LISTEN) { stop_listening(); return; }
    if (st == S_SPEAK) stop_voice();      /* a tap while she speaks: quiet, then listen */
    if (!mic_available()) { lv_label_set_text(status, "No microphone here: type your request below."); return; }
    say("listen", true);
}

/* -------------------------------------------------------------- events --- */

static void on_orb(lv_event_t *e) { activate(); }
static void back(lv_event_t *e) { ui_show_start(); }

static void kb_close(void)
{
    if (kb) { lv_obj_delete(kb); kb = NULL; }
    lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -20);
    lv_obj_remove_state(ta, LV_STATE_FOCUSED);
}

static void send_text(void)
{
    char b[300];
    snprintf(b, sizeof(b), "%s", lv_textarea_get_text(ta));
    lv_textarea_set_text(ta, "");
    kb_close();
    submit(b);
}

static void on_send(lv_event_t *e) { send_text(); }

static void on_kb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_READY) send_text();
    else kb_close();
}

static void on_ta(lv_event_t *e)
{
    if (kb) return;
    stop_listening();
    kb = lv_keyboard_create(lv_layer_top());
    lv_obj_set_size(kb, LV_PCT(100), 300);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(kb, ta);
    lv_obj_add_event_cb(kb, on_kb, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(kb, on_kb, LV_EVENT_CANCEL, NULL);
    lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -312);
}

static void on_chip(lv_event_t *e) { submit(lv_event_get_user_data(e)); }

static void on_unloaded(lv_event_t *e)
{
    stop_listening();
    stop_voice();
    listen_after = false;
    if (kb) kb_close();
}

static lv_obj_t *circle(uint32_t color, lv_opa_t opa)
{
    lv_obj_t *o = box(scr);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(o, opa, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

static void build(void)
{
    scr = lv_obj_create(NULL);
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0), 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(scr, on_unloaded, LV_EVENT_SCREEN_UNLOADED, NULL);
    lv_obj_t *c = subscreen(scr, "AURA", back);
    lv_obj_add_flag(c, LV_OBJ_FLAG_HIDDEN);

    orb_glow = circle(0x5a3fd6, 34);
    orb_mid = circle(0x6a3fe0, 70);
    orb_core = circle(0x7c4dff, LV_OPA_COVER);
    lv_obj_set_style_bg_grad_dir(orb_core, LV_GRAD_DIR_VER, 0);
    orb_hi = circle(0xffffff, 46);
    orb_arc = lv_arc_create(scr);
    lv_obj_set_size(orb_arc, 262, 262);
    lv_obj_set_pos(orb_arc, CX - 131, CY - 131);
    lv_arc_set_bg_angles(orb_arc, 0, 360);
    lv_arc_set_angles(orb_arc, 0, 80);
    lv_obj_remove_style(orb_arc, NULL, LV_PART_KNOB);
    lv_obj_set_style_arc_opa(orb_arc, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_color(orb_arc, lv_color_hex(0x9fe7f0), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(orb_arc, 4, LV_PART_INDICATOR);
    lv_obj_remove_flag(orb_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(orb_arc, LV_OBJ_FLAG_HIDDEN);
    /* the orb's touch area */
    lv_obj_t *hit = box(scr);
    lv_obj_set_size(hit, 300, 300);
    lv_obj_set_pos(hit, CX - 150, CY - 150);
    lv_obj_add_flag(hit, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(hit, on_orb, LV_EVENT_CLICKED, NULL);

    status = label(scr, F_BODY, C_MUTED, "");
    lv_obj_set_width(status, 900);
    lv_obj_set_style_text_align(status, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(status, LV_ALIGN_TOP_MID, 0, 420);
    heard = label(scr, F_BODY, C_DIM, "");
    lv_obj_set_width(heard, 860);
    lv_obj_set_style_text_align(heard, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(heard, LV_LABEL_LONG_DOT);
    lv_obj_align(heard, LV_ALIGN_TOP_MID, 0, 458);
    answer = label(scr, F_HEAD, C_TEXT, "");
    lv_obj_set_width(answer, 860);
    lv_obj_set_style_text_align(answer, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(answer, LV_LABEL_LONG_WRAP);
    lv_obj_align(answer, LV_ALIGN_TOP_MID, 0, 492);

    confirm_btn = pill_icon_button(scr, "circle-check", "Yes, do it", C_ACCENT, on_confirm, NULL);
    lv_obj_align(confirm_btn, LV_ALIGN_TOP_MID, 0, 560);
    lv_obj_add_flag(confirm_btn, LV_OBJ_FLAG_HIDDEN);

    /* suggestions */
    lv_obj_t *chips = box(scr);
    lv_obj_set_size(chips, 960, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(chips, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(chips, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(chips, 10, 0);
    lv_obj_align(chips, LV_ALIGN_BOTTOM_MID, 0, -96);
    static const char *const ex[] = {"Battery", "What is 12 times 7", "Set a timer for 5 minutes", "Open Settings", "Brightness 60%"};
    for (unsigned i = 0; i < sizeof(ex) / sizeof(ex[0]); i++) {
        lv_obj_t *b = pill_button(chips, ex[i], C_SURFACE_HI, on_chip, (void *)ex[i]);
        lv_obj_set_style_pad_ver(b, 8, 0);
        lv_obj_set_style_border_width(b, 1, 0);
        lv_obj_set_style_border_color(b, lv_color_hex(C_BORDER), 0);
    }

    /* typing, and the microphone */
    bar = box(scr);
    lv_obj_set_size(bar, 960, 60);
    lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -20);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(bar, 10, 0);
    ta = lv_textarea_create(bar);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_placeholder_text(ta, "Ask AURA...");
    lv_textarea_set_max_length(ta, 200);
    lv_obj_set_flex_grow(ta, 1);
    lv_obj_set_height(ta, 54);
    lv_obj_set_style_radius(ta, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(ta, lv_color_hex(C_SURFACE), 0);
    lv_obj_set_style_border_color(ta, lv_color_hex(C_BORDER), 0);
    lv_obj_set_style_text_color(ta, lv_color_hex(C_TEXT), 0);
    lv_obj_set_style_pad_left(ta, 22, 0);
    lv_obj_add_event_cb(ta, on_ta, LV_EVENT_FOCUSED, NULL);
    lv_obj_add_event_cb(ta, on_ta, LV_EVENT_CLICKED, NULL);
    lv_obj_t *send = pill_icon_button(bar, "chevron-right", "", C_SURFACE_HI, on_send, NULL);
    lv_obj_set_size(send, 54, 54);
    mic_btn = lv_button_create(bar);
    lv_obj_set_size(mic_btn, 54, 54);
    lv_obj_set_style_radius(mic_btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_shadow_width(mic_btn, 0, 0);
    lv_obj_center(icon_img(mic_btn, "mic", 28, C_TEXT));
    lv_obj_add_event_cb(mic_btn, on_orb, LV_EVENT_CLICKED, NULL);

    set_state(S_IDLE);
    anim = lv_timer_create(animate, 33, NULL);
}

/* ctl.c: type into AURA (tests) */
void aura_ui_ask(const char *text)
{
    if (!scr || lv_screen_active() != scr) ui_show_aura();
    submit(text);
}

void aura_ui_listen(void)
{
    if (!scr || lv_screen_active() != scr) ui_show_aura();
    activate();
}

void ui_show_aura(void)
{
    bool first = !scr;
    if (first) aura_voice_load();
    if (!scr) build();
    if (!mic_available()) lv_obj_add_flag(mic_btn, LV_OBJ_FLAG_HIDDEN);
    if (lv_screen_active() != scr) lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_FADE_IN, app_anim_ms(200), 0, false);
    (void)first;
    if (access(WELCOMED, F_OK)) {
        /* the first time: AURA introduces itself */
        lv_label_set_text(heard, "");
        lv_label_set_text(answer, "Hi, I'm AURA. I can open apps, set brightness and volume, do sums, and keep timers and "
                                  "alarms. Tap the orb and speak, or type below.");
        say("welcome", false);
        mkdir("/etc/cascadia-ui", 0755);
        FILE *f = fopen(WELCOMED, "w");
        if (f) fclose(f);
        return;
    }
    lv_label_set_text(heard, "");
    lv_label_set_text(answer, "");
    activate();
}

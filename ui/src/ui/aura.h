/*
 * AURA v0.1, Slate OS's assistant (docs/AURA.md).
 *
 *   aura_engine.c   requests: the local command engine (apps, brightness,
 *                   volume, battery, time, sums, timers, alarms), and the
 *                   providers for what it cannot do itself
 *   aura_ui.c       the screen: the orb, the voice, listening, typing
 *
 * AURA runs nothing but its own commands: no shell, no way around the
 * administrator (what needs one asks, as the rest of Slate OS does).
 */
#ifndef SLATE_UI_AURA_H
#define SLATE_UI_AURA_H

#include <stdbool.h>

typedef enum {
    AURA_DONE,          /* answered (and done, if it was something to do) */
    AURA_PENDING,       /* working on it: the answer comes later */
    AURA_OFFLINE,       /* it needs the internet, and there is none */
    AURA_ADMIN,         /* it needs the administrator: asked, done after */
    AURA_UNKNOWN,       /* not something AURA can do */
} aura_kind_t;

typedef struct {
    aura_kind_t kind;
    char reply[600];
} aura_result_t;

typedef void (*aura_reply_cb)(const aura_result_t *r);

void aura_engine_init(void);
/* text: what was said or typed.  cb: now, or later for AURA_PENDING */
void aura_request(const char *text, aura_reply_cb cb);
bool aura_online(void);             /* a default route out */
/* the JSGF grammar of what AURA understands (the apps' names included),
 * for aura-listen; 0 or -1 */
int aura_write_grammar(const char *path);

/* ---------------------------------------------------------- providers ---
 * For what the local engine cannot do.  Configured in /etc/slate/aura.conf
 * (root's: apps cannot change where AURA sends things):
 *
 *   llm=ollama
 *   ollama_url=http://192.0.2.20:11434
 *   ollama_model=llama3.2:1b
 *   tts=elevenlabs
 *   elevenlabs_voice=VOICE_ID
 *   elevenlabs_key_file=/etc/slate/aura-elevenlabs.key   (root, 0600)
 *
 * A provider's request runs as the user slate (wget), never as root.
 */
typedef void (*aura_text_cb)(const char *reply, void *user);   /* NULL: failed */
typedef struct {
    const char *name;
    bool (*configured)(void);
    int (*ask)(const char *prompt, aura_text_cb done, void *user);
} aura_llm_t;

typedef void (*aura_audio_cb)(const char *wav_path, void *user);   /* NULL: failed */
typedef struct {
    const char *name;
    bool (*configured)(void);
    int (*speak)(const char *text, aura_audio_cb done, void *user);
} aura_tts_t;

const aura_llm_t *aura_llm(void);   /* the configured one, or NULL */
const aura_tts_t *aura_tts(void);

#endif

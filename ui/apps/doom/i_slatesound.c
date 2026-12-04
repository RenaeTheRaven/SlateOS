/*
 * Doom's sound effects on Slate OS, without SDL: the DMX samples (8-bit,
 * 11025 Hz, in the WAD) mixed on a thread into 22050 Hz signed 16-bit
 * stereo, with each channel's volume and separation, and written to aplay
 * (alsa-utils, in the image) through a pipe -- the pipe's back-pressure
 * paces the mixer.  No music yet (Doom's is OPL synthesis: a later step);
 * the music module is silent.
 */
#include "doomtype.h"
#include "i_sound.h"
#include "m_misc.h"
#include "w_wad.h"
#include "z_zone.h"
#include "deh_str.h"

#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define RATE 22050
#define CHANNELS 16
#define CHUNK 512                   /* frames per write: ~23 ms */

typedef struct { const uint8_t *data; uint32_t len, rate; } sample_t;
typedef struct { const sample_t *s; uint32_t pos, step; int lvol, rvol; } chan_t;

/* i_sound.c binds these to the config whenever FEATURE_SOUND is on */
int use_libsamplerate = 0;
float libsamplerate_scale = 0.65f;

static chan_t ch[CHANNELS];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t mixer;
static FILE *out;
static volatile int running;
static boolean use_prefix;

static void vols(int vol, int sep, int *l, int *r)
{
    /* vol 0..127, sep 0 (left) .. 254 (right) */
    *l = vol * (254 - sep) / 127;
    *r = vol * sep / 127;
}

static void *mix(void *arg)
{
    static int16_t buf[CHUNK * 2];
    while (running) {
        pthread_mutex_lock(&lock);
        for (int i = 0; i < CHUNK; i++) {
            int l = 0, r = 0;
            for (int c = 0; c < CHANNELS; c++) {
                chan_t *k = &ch[c];
                if (!k->s) continue;
                uint32_t p = k->pos >> 16;
                if (p >= k->s->len) { k->s = NULL; continue; }
                int v = ((int)k->s->data[p] - 128) * 64;
                l += v * k->lvol >> 8;
                r += v * k->rvol >> 8;
                k->pos += k->step;
            }
            buf[2 * i] = (int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
            buf[2 * i + 1] = (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
        }
        pthread_mutex_unlock(&lock);
        if (fwrite(buf, sizeof(buf), 1, out) != 1) break;   /* aplay went away */
    }
    return NULL;
}

static boolean Init(boolean use_sfx_prefix)
{
    use_prefix = use_sfx_prefix;
    signal(SIGPIPE, SIG_IGN);
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "exec aplay -q -t raw -f S16_LE -c 2 -r %d -B 80000 2>/dev/null", RATE);
    out = popen(cmd, "w");
    if (!out) return false;
    setvbuf(out, NULL, _IONBF, 0);
    running = 1;
    if (pthread_create(&mixer, NULL, mix, NULL) != 0) { pclose(out); out = NULL; return false; }
    return true;
}

static void Shutdown(void)
{
    if (!out) return;
    running = 0;
    pthread_join(mixer, NULL);
    pclose(out);
    out = NULL;
}

static void lump_name(sfxinfo_t *sfx, char *buf, size_t len)
{
    if (sfx->link) sfx = sfx->link;
    if (use_prefix) M_snprintf(buf, len, "ds%s", DEH_String(sfx->name));
    else M_StringCopy(buf, DEH_String(sfx->name), len);
}

static int GetSfxLumpNum(sfxinfo_t *sfx)
{
    char n[9];
    lump_name(sfx, n, sizeof(n));
    return W_GetNumForName(n);
}

/* the sample in the WAD's DMX lump: 8-byte header, 16 bytes of padding at
 * each end (as Chocolate Doom reads it) */
static sample_t *cache(sfxinfo_t *sfx)
{
    if (sfx->driver_data) return sfx->driver_data;
    if (sfx->lumpnum < 0) return NULL;
    const uint8_t *d = W_CacheLumpNum(sfx->lumpnum, PU_STATIC);
    unsigned len = W_LumpLength(sfx->lumpnum);
    if (len < 8 || d[0] != 3 || d[1] != 0) return NULL;
    uint32_t rate = d[2] | d[3] << 8, n = d[4] | d[5] << 8 | d[6] << 16 | (uint32_t)d[7] << 24;
    if (n > len - 8 || n <= 48) return NULL;
    sample_t *s = malloc(sizeof(*s));
    s->data = d + 8 + 16;
    s->len = n - 32;
    s->rate = rate ? rate : 11025;
    sfx->driver_data = s;
    return s;
}

static void CacheSounds(sfxinfo_t *sounds, int num)
{
    for (int i = 0; i < num; i++) {
        char n[9];
        lump_name(&sounds[i], n, sizeof(n));
        sounds[i].lumpnum = W_CheckNumForName(n);
        if (sounds[i].lumpnum >= 0) cache(&sounds[i]);
    }
}

static void Update(void) {}

static void UpdateSoundParams(int c, int vol, int sep)
{
    if (c < 0 || c >= CHANNELS) return;
    pthread_mutex_lock(&lock);
    vols(vol, sep, &ch[c].lvol, &ch[c].rvol);
    pthread_mutex_unlock(&lock);
}

static int StartSound(sfxinfo_t *sfx, int c, int vol, int sep)
{
    if (c < 0 || c >= CHANNELS || !out) return -1;
    if (sfx->lumpnum < 0) sfx->lumpnum = GetSfxLumpNum(sfx);
    sample_t *s = cache(sfx);
    if (!s) return -1;
    pthread_mutex_lock(&lock);
    ch[c].s = s;
    ch[c].pos = 0;
    ch[c].step = (uint32_t)(((uint64_t)s->rate << 16) / RATE);
    vols(vol, sep, &ch[c].lvol, &ch[c].rvol);
    pthread_mutex_unlock(&lock);
    return c;
}

static void StopSound(int c)
{
    if (c < 0 || c >= CHANNELS) return;
    pthread_mutex_lock(&lock);
    ch[c].s = NULL;
    pthread_mutex_unlock(&lock);
}

static boolean SoundIsPlaying(int c)
{
    return c >= 0 && c < CHANNELS && ch[c].s != NULL;
}

static snddevice_t devices[] = {SNDDEVICE_SB, SNDDEVICE_PAS, SNDDEVICE_GUS, SNDDEVICE_WAVEBLASTER,
                                SNDDEVICE_SOUNDCANVAS, SNDDEVICE_AWE32};

sound_module_t DG_sound_module = {
    devices, sizeof(devices) / sizeof(devices[0]), Init, Shutdown, GetSfxLumpNum, Update,
    UpdateSoundParams, StartSound, StopSound, SoundIsPlaying, CacheSounds,
};

/* the music: silent for now */
static boolean M_Init(void) { return true; }
static void M_None(void) {}
static void M_Vol(int v) { (void)v; }
static void *M_Reg(void *d, int l) { (void)d; (void)l; return (void *)1; }
static void M_Unreg(void *h) { (void)h; }
static void M_Play(void *h, boolean loop) { (void)h; (void)loop; }
static boolean M_Playing(void) { return false; }

music_module_t DG_music_module = {
    devices, sizeof(devices) / sizeof(devices[0]), M_Init, M_None, M_Vol, M_None, M_None, M_Reg, M_Unreg,
    M_Play, M_None, M_Playing, M_None,
};

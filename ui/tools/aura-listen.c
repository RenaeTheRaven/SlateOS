/*
 * aura-listen -- one spoken request from the iPad's microphone.
 *
 *   aura-listen [--file RAW48K] MODEL_DIR DICT GRAMMAR.jsgf OUT.wav
 *
 * The microphone through arecord: the iPad 2's CS42L63 at 48 kHz.  Its two
 * channels are the same microphone (measured: identical), so one is used.
 * Then:
 *   - a high-pass at ~90 Hz (the DC and the rumble out);
 *   - a 31-tap windowed-sinc low-pass at 7 kHz and every third sample: 16 kHz;
 *   - WebRTC's endpointer (PocketSphinx) on a copy at 4x; the voice it finds
 *     ends only after about a second of quiet, so a pause in a sentence does
 *     not cut it off.  Up to 15 s.
 *
 * The request is written to OUT.wav (16 kHz mono, normalised to -3 dBFS)
 * for the online recogniser (Whisper, through aura-cloud), and decoded here
 * too with PocketSphinx and a grammar of AURA's commands, for when there is
 * no internet: that guess is only ever offered for confirmation, since a
 * grammar fits any sound to some command.
 *
 * On stdout, a line at a time:
 *   level N                    the microphone, 0..100, ten times a second
 *   speech                     a voice has started
 *   audio PATH SECS PEAK CLIP  the request; PEAK in dBFS before normalising,
 *                              CLIP samples at full scale
 *   offline 0 TEXT             the offline guess (AURA asks before acting on it)
 *   none                       no voice (6 s), or too short to keep
 *
 * It runs as the user slate.  AURA starts it only after her own voice has
 * stopped, and stops it before she speaks: it never hears her.
 */
#include <pocketsphinx.h>

#include <ctype.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define RATE 16000
#define MAX_S 15
#define VAD_GAIN 4

static void out(const char *fmt, const char *s)
{
    printf(fmt, s);
    fflush(stdout);
}

/* --------------------------------------------- the dictionary, the grammar */

static char gwords[4096][32], found[4096];
static int gnw;

static int trim_dict(const char *full, const char *gram, const char *small)
{
    FILE *g = fopen(gram, "r");
    if (!g) return -1;
    int c, l = 0;
    char w[32];
    bool in_tag = false;
    while ((c = fgetc(g)) != EOF) {
        if (c == '<') in_tag = true;
        if (in_tag) { if (c == '>') in_tag = false; continue; }
        if (isalpha(c) || c == '\'') { if (l < 31) w[l++] = (char)tolower(c); continue; }
        if (l) {
            w[l] = 0;
            l = 0;
            if (!strcmp(w, "grammar") || !strcmp(w, "public") || !strcmp(w, "jsgf") || !strcmp(w, "v")) continue;
            bool dup = false;
            for (int i = 0; i < gnw && !dup; i++) dup = !strcmp(gwords[i], w);
            if (!dup && gnw < 4096) snprintf(gwords[gnw++], sizeof(gwords[0]), "%s", w);
        }
    }
    fclose(g);
    FILE *f = fopen(full, "r"), *o = fopen(small, "w");
    if (!f || !o) { if (f) fclose(f); if (o) fclose(o); return -1; }
    char line[256];
    int kept = 0;
    while (fgets(line, sizeof(line), f)) {
        char head[40];
        if (sscanf(line, "%39s", head) != 1) continue;
        char *paren = strchr(head, '(');
        if (paren) *paren = 0;
        for (int i = 0; i < gnw; i++)
            if (!strcmp(gwords[i], head)) { fputs(line, o); kept++; found[i] = 1; break; }
    }
    fclose(f);
    fclose(o);
    return kept ? 0 : -1;
}

/* the grammar again, its words missing from the dictionary made <NULL> */
static int clean_grammar(const char *gram, const char *outp)
{
    FILE *g = fopen(gram, "r"), *o = fopen(outp, "w");
    if (!g || !o) { if (g) fclose(g); if (o) fclose(o); return -1; }
    int c, l = 0, semis = 0;
    char w[32];
    bool in_tag = false, header = true;
    while ((c = fgetc(g)) != EOF) {
        if (header) { fputc(c, o); if (c == ';' && ++semis == 2) header = false; continue; }
        if (c == '<') in_tag = true;
        if (in_tag) { fputc(c, o); if (c == '>') in_tag = false; continue; }
        if ((isalpha(c) || c == '\'') && l < 31) { w[l++] = (char)c; continue; }
        if (l) {
            w[l] = 0;
            char lw[32];
            for (int i = 0; i <= l; i++) lw[i] = (char)tolower((unsigned char)w[i]);
            bool ok = !strcmp(lw, "public");
            for (int i = 0; i < gnw && !ok; i++) ok = found[i] && !strcmp(gwords[i], lw);
            fputs(ok ? w : "<NULL>", o);
            l = 0;
        }
        fputc(c, o);
    }
    fclose(g);
    fclose(o);
    return 0;
}

/* --------------------------------------------------------------- audio --- */

/* 31 taps, cutoff 7 kHz at 48 kHz, Hamming-windowed sinc */
static float fir[31];
static void fir_init(void)
{
    double fc = 7000.0 / 48000, sum = 0;
    for (int i = 0; i < 31; i++) {
        int m = i - 15;
        double h = m ? sin(2 * M_PI * fc * m) / (M_PI * m) : 2 * fc;
        h *= 0.54 - 0.46 * cos(2 * M_PI * i / 30);
        fir[i] = (float)h;
        sum += h;
    }
    for (int i = 0; i < 31; i++) fir[i] = (float)(fir[i] / sum);
}

static void wav_write(const char *path, const int16_t *s, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (!f) return;
    uint32_t data = (uint32_t)(n * 2), riff = 36 + data, sr = RATE, br = RATE * 2, fmt = 16;
    uint16_t pcm = 1, ch = 1, ba = 2, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fmt, 4, 1, f); fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&sr, 4, 1, f);
    fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
    fwrite(s, 2, n, f);
    fclose(f);
    chmod(path, 0644);      /* aura-cloud (the user aura) reads it */
}

int main(int argc, char **argv)
{
    const char *file = NULL;
    if (argc == 7 && !strcmp(argv[1], "--file")) { file = argv[2]; argv += 2; argc -= 2; }
    if (argc != 5) { fprintf(stderr, "usage: aura-listen [--file RAW48K] MODEL_DIR DICT GRAMMAR OUT.wav\n"); return 2; }
    const char *outwav = argv[4];
    signal(SIGPIPE, SIG_IGN);
    alarm(30);              /* whatever happens, never longer than this */
    fir_init();

    char small[] = "/tmp/aura-dict-XXXXXX", gram[] = "/tmp/aura-gram-XXXXXX";
    int fd = mkstemp(small);
    if (fd < 0) return 1;
    close(fd);
    fd = mkstemp(gram);
    if (fd < 0) return 1;
    close(fd);
    if (trim_dict(argv[2], argv[3], small) || clean_grammar(argv[3], gram)) { unlink(small); unlink(gram); return 1; }
    err_set_loglevel(ERR_FATAL);
    ps_config_t *cfg = ps_config_init(NULL);
    ps_config_set_str(cfg, "hmm", argv[1]);
    ps_config_set_str(cfg, "dict", small);
    ps_config_set_str(cfg, "jsgf", gram);
    ps_config_set_int(cfg, "samprate", RATE);
    /* no lattice ("bestpath"): its posterior took minutes on some requests
     * (seen on the iPad), and an offline guess is confirmed, not trusted */
    ps_decoder_t *ps = ps_init(cfg);
    unlink(small);
    unlink(gram);
    if (!ps) { fprintf(stderr, "aura-listen: the decoder did not start\n"); return 1; }
    /* about a second of quiet ends it */
    ps_endpointer_t *ep = ps_endpointer_init(1.0, 0.9, PS_VAD_LOOSE, RATE, 0);
    if (!ep) return 1;
    size_t fs = ps_endpointer_frame_size(ep);

    int pf[2];
    if (pipe(pf)) return 1;
    pid_t rec = -1;
    if (!file) {
        rec = fork();
        if (rec < 0) return 1;
        if (rec == 0) {
            dup2(pf[1], 1);
            close(pf[0]);
            close(pf[1]);
            int null = open("/dev/null", O_WRONLY);
            if (null >= 0) dup2(null, 2);
            execlp("arecord", "arecord", "-q", "-D", "hw:0,0", "-f", "S16_LE", "-r", "48000", "-c", "2", "-t", "raw", (char *)NULL);
            _exit(127);
        }
    }
    close(pf[1]);
    FILE *mic = file ? fopen(file, "rb") : fdopen(pf[0], "r");
    if (!mic) return 1;

    /* every raw sample at 16 kHz since the start: the request is cut from
     * here by the endpointer's times, not from its amplified copy */
    #define RAW_MAX ((MAX_S + 7) * RATE)
    static int16_t raw[RAW_MAX];
    size_t rn = 0, un = 0;
    static int16_t in[2 * 3 * 1024];
    static float hist[30 + 3 * 1024];
    int16_t vad[1024];
    float hp_x = 0, hp_y = 0;
    double level_acc = 0;
    int level_n = 0;
    long frames = 0;
    bool speaking = false;
    const long wait_frames = 6L * RATE / (long)fs, max_frames = (MAX_S + 6L) * RATE / (long)fs;

    for (;;) {
        size_t need = fs * 3 * 2, have = 0;
        while (have < need) {
            size_t r = fread(in + have, 2, need - have, mic);
            if (!r) break;
            have += r;
        }
        if (have < need) break;
        /* the left channel, high-passed, after the filter's history */
        memmove(hist, hist + fs * 3, sizeof(float) * 30);
        for (size_t i = 0; i < fs * 3; i++) {
            float x = in[i * 2];
            hp_y = 0.988f * (hp_y + x - hp_x);      /* ~90 Hz at 48 kHz */
            hp_x = x;
            hist[30 + i] = hp_y;
        }
        for (size_t i = 0; i < fs; i++) {
            float acc = 0;
            const float *h = hist + i * 3;
            for (int k = 0; k < 31; k++) acc += h[k] * fir[k];
            int v = (int)lrintf(acc);
            if (rn < RAW_MAX) raw[rn++] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            int g = v * VAD_GAIN;
            vad[i] = (int16_t)(g > 32767 ? 32767 : g < -32768 ? -32768 : g);
            level_acc += (double)vad[i] * vad[i];
        }
        level_n += (int)fs;
        frames++;
        if (level_n >= RATE / 10) {
            double db = 10 * log10(level_acc / level_n + 1);
            char b[16];
            snprintf(b, sizeof(b), "%d", (int)(db < 30 ? 0 : db > 80 ? 100 : (db - 30) * 2));
            out("level %s\n", b);
            level_acc = 0;
            level_n = 0;
        }
        const int16_t *sp = ps_endpointer_process(ep, vad);
        if (sp) {
            if (!speaking) {
                speaking = true;
                out("%s\n", "speech");
                ps_start_utt(ps);
            }
            ps_process_raw(ps, sp, fs, FALSE, FALSE);
            un += fs;
        }
        if (speaking && !ps_endpointer_in_speech(ep)) break;
        if ((!speaking && frames > wait_frames) || frames > max_frames || un >= (size_t)MAX_S * RATE) break;
    }
    if (rec > 0) kill(rec, SIGTERM);
    fclose(mic);
    if (rec > 0) waitpid(rec, NULL, 0);

    if (!speaking || un < RATE / 4) {   /* no voice, or under a quarter of a second */
        out("%s\n", "none");
        return 0;
    }
    ps_end_utt(ps);
    int32 score;
    const char *hyp = ps_get_hyp(ps, &score);
    (void)score;

    /* the request out of the raw samples: from the endpointer's start (less
     * 0.2 s) to its end (and 0.3 s more) */
    double t0 = ps_endpointer_speech_start(ep) - 0.2, t1 = ps_endpointer_speech_end(ep) + 0.3;
    if (t1 <= t0) t1 = t0 + (double)un / RATE;
    size_t a0 = t0 > 0 ? (size_t)(t0 * RATE) : 0, a1 = (size_t)(t1 * RATE);
    if (a1 > rn) a1 = rn;
    if (a0 >= a1) a0 = a1 > (size_t)RATE ? a1 - RATE : 0;
    int16_t *utt = raw + a0;
    un = a1 - a0;
    /* clipping, then normalised for the online recogniser: -3 dBFS, at most 16x */
    int peak = 1;
    long clips = 0;
    for (size_t i = 0; i < un; i++) {
        int a = abs(utt[i]);
        if (a > peak) peak = a;
        if (a >= 32700) clips++;
    }
    double g = 23197.0 / peak;
    if (g > 16) g = 16;
    for (size_t i = 0; i < un; i++) {
        int v = (int)lrint(utt[i] * g);
        utt[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    wav_write(outwav, utt, un);
    char b[400];
    /* the peak as it was at the microphone (before the VAD's 4x) */
    snprintf(b, sizeof(b), "%s %.2f %.1f %ld", outwav, (double)un / RATE, 20 * log10(peak / 32768.0), clips);
    out("audio %s\n", b);
    snprintf(b, sizeof(b), "0 %s", hyp ? hyp : "");
    out("offline %s\n", b);
    ps_endpointer_free(ep);
    ps_free(ps);
    ps_config_free(cfg);
    return 0;
}

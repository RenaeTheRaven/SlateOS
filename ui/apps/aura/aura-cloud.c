/*
 * aura-cloud -- AURA's cloud voice and mind, for Slate OS (docs/AURA.md).
 *
 *   aura-cloud hear WAV              Whisper Large V3 (Groq): what was said
 *   aura-cloud ask  CONVERSATION [TOOLS.json]
 *                                    GPT-OSS (Groq): "say TEXT", or "call ID NAME ARGS"
 *                                    lines when it asks for AURA's functions
 *   aura-cloud say  TEXTFILE         ElevenLabs, AURA's voice: PCM on stdout as it
 *                                    streams in (22050 Hz, mono, S16), cached
 *   aura-cloud play FILE             a cached reply or a .wav (AURA's recorded
 *                                    lines): PCM on stdout
 *
 * Slate OS runs it as the user "aura" -- not root, not "slate" (the apps'
 * user) -- because only aura can read /etc/slate/aura/secrets (root:aura,
 * 0640), pushed by ui/scripts/aura-keys.sh and never in an image, git or
 * the saved state:
 *   GROQ_API_KEY=...  ELEVENLABS_API_KEY=...  ELEVENLABS_VOICE_ID=...
 * The keys go only into the TLS connection's headers: never on a command
 * line, in the environment, a log or an error message.
 *
 * HTTPS through the iPad's own OpenSSL: the certificate chain against
 * /etc/ssl/certs, and the host name, are both checked.
 *
 * CONVERSATION: one turn a line, the newest last:
 *   user<TAB>text        assistant<TAB>text
 *   call<TAB>ID<TAB>NAME<TAB>ARGS     AURA's earlier request for a function
 *   result<TAB>ID<TAB>JSON            what the function gave back
 * TOOLS.json: the functions GPT-OSS may ask for (OpenAI's "tools" array) --
 * AURA validates and runs them itself; nothing here runs anything.  The volume (0..100, AURA_VOICE_VOL) scales what is
 * played.  The cache (/var/cache/aura, aura's): a reply is fetched once per
 * text, voice and model (a SHA-256 of them names it), and kept up to 16 MB,
 * the oldest going first.
 *
 * Exit: 0 done; 2 not set up (no keys, no voice); 3 not reachable (network,
 * a server error); 4 out of credits or refused (quota, a bad key).
 */
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/ssl.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define SECRETS "/etc/slate/aura/secrets"
#define CONF "/etc/slate/aura.conf"
#define CACHE "/var/cache/aura"
#define CACHE_MAX (16L << 20)
#define RATE 22050

static char groq_key[160], el_key[160], voice[64];
static char model[64] = "openai/gpt-oss-20b", tts_model[48] = "eleven_flash_v2_5";
static int vol = 100;

static void wipe(void)
{
    /* the keys out of memory before exit (they are never written anywhere) */
    memset(groq_key, 0, sizeof(groq_key));
    memset(el_key, 0, sizeof(el_key));
}

static void load(void)
{
    FILE *f = fopen(SECRETS, "r");
    if (f) {
        char line[256];
        while (fgets(line, sizeof(line), f)) {
            line[strcspn(line, "\r\n")] = 0;
            char *v = strchr(line, '=');
            if (!v) continue;
            *v++ = 0;
            if (*v == '"' || *v == '\'') { v++; v[strcspn(v, "\"'")] = 0; }
            if (!strcmp(line, "GROQ_API_KEY")) snprintf(groq_key, sizeof(groq_key), "%s", v);
            else if (!strcmp(line, "ELEVENLABS_API_KEY")) snprintf(el_key, sizeof(el_key), "%s", v);
            else if (!strcmp(line, "ELEVENLABS_VOICE_ID")) snprintf(voice, sizeof(voice), "%s", v);
            memset(line, 0, sizeof(line));
        }
        fclose(f);
    }
    f = fopen(CONF, "r");
    if (f) {
        char line[200];
        while (fgets(line, sizeof(line), f)) {
            sscanf(line, "groq_model=%63s", model);
            sscanf(line, "elevenlabs_model=%47s", tts_model);
        }
        fclose(f);
    }
    if (getenv("AURA_VOICE_VOL")) vol = atoi(getenv("AURA_VOICE_VOL"));
    vol = vol < 0 ? 0 : vol > 100 ? 100 : vol;
    atexit(wipe);
}

/* ------------------------------------------------------------ HTTPS --- */

typedef int (*sink_t)(const char *b, size_t n, void *u);
static int body_status;     /* the status of the body being handed to a sink */

static int tcp(const char *host)
{
    struct addrinfo hints = {0}, *res, *r;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, "443", &hints, &res)) return -1;
    int s = -1;
    for (r = res; r && s < 0; r = r->ai_next) {
        s = socket(r->ai_family, r->ai_socktype | SOCK_CLOEXEC, r->ai_protocol);
        if (s < 0) continue;
        struct timeval tv = {30, 0};
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        if (connect(s, r->ai_addr, r->ai_addrlen)) { close(s); s = -1; }
    }
    freeaddrinfo(res);
    return s;
}

/* POST host path, with one header of credentials and a JSON body; the
 * response body to sink (chunked or not).  The HTTP status, or -1. */
static int post(const char *host, const char *path, const char *auth_hdr, const char *ctype, const char *body, size_t blen,
                sink_t sink, void *u)
{
    SSL_CTX *ctx = SSL_CTX_new(TLS_client_method());
    if (!ctx) return -1;
    SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
    SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, NULL);
    if (SSL_CTX_set_default_verify_paths(ctx) != 1) { SSL_CTX_free(ctx); return -1; }
    int s = tcp(host);
    if (s < 0) { SSL_CTX_free(ctx); return -1; }
    SSL *ssl = SSL_new(ctx);
    SSL_set_fd(ssl, s);
    SSL_set_tlsext_host_name(ssl, host);
    SSL_set1_host(ssl, host);                   /* the name on the certificate */
    int status = -1;
    if (SSL_connect(ssl) != 1 || SSL_get_verify_result(ssl) != X509_V_OK) {
        fprintf(stderr, "aura-cloud: %s: TLS failed (certificate or network)\n", host);
        goto out;
    }
    char head[1024];
    int hl = snprintf(head, sizeof(head),
                      "POST %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: SlateOS-AURA/0.3\r\nContent-Type: %s\r\n"
                      "Accept: */*\r\nContent-Length: %zu\r\nConnection: close\r\n",
                      path, host, ctype, blen);
    if (SSL_write(ssl, head, hl) <= 0 || SSL_write(ssl, auth_hdr, (int)strlen(auth_hdr)) <= 0 ||
        SSL_write(ssl, "\r\n", 2) <= 0)
        goto out;
    for (size_t sent = 0; sent < blen;) {
        int w = SSL_write(ssl, body + sent, (int)(blen - sent > 65536 ? 65536 : blen - sent));
        if (w <= 0) goto out;
        sent += (size_t)w;
    }
    /* the response's head */
    static char buf[65536];
    size_t n = 0;
    char *end = NULL;
    while (!end && n < sizeof(buf) - 1) {
        int r = SSL_read(ssl, buf + n, (int)(sizeof(buf) - 1 - n));
        if (r <= 0) goto out;
        n += (size_t)r;
        buf[n] = 0;
        end = strstr(buf, "\r\n\r\n");
    }
    if (!end || sscanf(buf, "HTTP/%*s %d", &status) != 1) { status = -1; goto out; }
    body_status = status;
    bool chunked = false;
    for (char *h = strstr(buf, "\r\n"); h && h < end; h = strstr(h + 2, "\r\n"))
        if (!strncasecmp(h + 2, "Transfer-Encoding:", 18) && strstr(h + 2, "chunked") && strstr(h + 2, "chunked") < end) chunked = true;
    char *p = end + 4;
    size_t have = n - (size_t)(p - buf);
    memmove(buf, p, have);
    n = have;
    if (!chunked) {
        for (;;) {
            if (n && sink(buf, n, u)) break;
            n = 0;
            int r = SSL_read(ssl, buf, sizeof(buf));
            if (r <= 0) break;
            n = (size_t)r;
        }
    } else {
        /* chunk: HEX\r\n DATA \r\n ... 0\r\n\r\n */
        for (;;) {
            char *nl;
            while (!(nl = memchr(buf, '\n', n))) {
                int r = SSL_read(ssl, buf + n, (int)(sizeof(buf) - n));
                if (r <= 0) goto out;
                n += (size_t)r;
            }
            size_t len = strtoul(buf, NULL, 16);
            size_t skip = (size_t)(nl - buf) + 1;
            memmove(buf, buf + skip, n - skip);
            n -= skip;
            if (!len) break;
            while (len) {
                while (!n) {
                    int r = SSL_read(ssl, buf, sizeof(buf));
                    if (r <= 0) goto out;
                    n = (size_t)r;
                }
                size_t take = n < len ? n : len;
                if (sink(buf, take, u)) goto out;
                memmove(buf, buf + take, n - take);
                n -= take;
                len -= take;
            }
            while (n < 2) {
                int r = SSL_read(ssl, buf + n, (int)(sizeof(buf) - n));
                if (r <= 0) goto out;
                n += (size_t)r;
            }
            memmove(buf, buf + 2, n - 2);   /* the chunk's \r\n */
            n -= 2;
        }
    }
out:
    SSL_free(ssl);
    close(s);
    SSL_CTX_free(ctx);
    return status;
}

/* --------------------------------------------------------------- JSON --- */

static void jstr(char *out, size_t cap, const char *s)
{
    size_t o = 0;
    out[o++] = '"';
    for (; *s && o + 8 < cap; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { out[o++] = '\\'; out[o++] = (char)c; }
        else if (c == '\n') { out[o++] = '\\'; out[o++] = 'n'; }
        else if (c < 0x20) o += (size_t)snprintf(out + o, cap - o, "\\u%04x", c);
        else out[o++] = (char)c;
    }
    out[o++] = '"';
    out[o] = 0;
}

/* the string value after key (the first one), unescaped into out (UTF-8) */
static bool jget(const char *json, const char *key, char *out, size_t cap)
{
    char k[64];
    snprintf(k, sizeof(k), "\"%s\"", key);
    const char *p = strstr(json, k);
    if (!p) return false;
    p += strlen(k);
    while (*p == ' ' || *p == ':') p++;
    if (*p != '"') return false;
    p++;
    size_t o = 0;
    for (; *p && *p != '"' && o + 4 < cap; p++) {
        if (*p != '\\') { out[o++] = *p; continue; }
        p++;
        if (*p == 'n') out[o++] = '\n';
        else if (*p == 't') out[o++] = ' ';
        else if (*p == 'u' && p[1] && p[2] && p[3] && p[4]) {
            unsigned cp;
            sscanf(p + 1, "%4x", &cp);
            p += 4;
            if (cp >= 0xd800 && cp < 0xdc00 && p[1] == '\\' && p[2] == 'u') {   /* a surrogate pair */
                unsigned lo;
                sscanf(p + 3, "%4x", &lo);
                cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
                p += 6;
            }
            if (cp < 0x80) out[o++] = (char)cp;
            else if (cp < 0x800) { out[o++] = (char)(0xc0 | cp >> 6); out[o++] = (char)(0x80 | (cp & 63)); }
            else if (cp < 0x10000) { out[o++] = (char)(0xe0 | cp >> 12); out[o++] = (char)(0x80 | (cp >> 6 & 63)); out[o++] = (char)(0x80 | (cp & 63)); }
            else if (o + 4 < cap) { out[o++] = (char)(0xf0 | cp >> 18); out[o++] = (char)(0x80 | (cp >> 12 & 63)); out[o++] = (char)(0x80 | (cp >> 6 & 63)); out[o++] = (char)(0x80 | (cp & 63)); }
        } else out[o++] = *p;
    }
    out[o] = 0;
    return true;
}

typedef struct { char *b; size_t n, cap; } mem_t;
static int to_mem(const char *b, size_t n, void *u)
{
    mem_t *m = u;
    if (m->n + n + 1 > m->cap) return 1;
    memcpy(m->b + m->n, b, n);
    m->n += n;
    m->b[m->n] = 0;
    return 0;
}

/* ---------------------------------------------------------------- ask --- */

static char *slurp(const char *path, size_t max)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *b = malloc(max + 1);
    size_t n = b ? fread(b, 1, max, f) : 0;
    fclose(f);
    if (b) b[n] = 0;
    return b;
}

static int ask(const char *conv, const char *tools)
{
    if (!groq_key[0]) { fprintf(stderr, "aura-cloud: no Groq key (ui/scripts/aura-keys.sh push)\n"); return 2; }
    FILE *f = fopen(conv, "r");
    if (!f) return 2;
    static char body[48000], q[8000], q2[4000];
    size_t o = (size_t)snprintf(body, sizeof(body), "{\"model\":\"%s\",\"max_completion_tokens\":500,\"reasoning_effort\":\"low\","
                                "\"include_reasoning\":false,\"temperature\":0.6,\"messages\":[{\"role\":\"system\",\"content\":", model);
    jstr(q, sizeof(q),
         "You are AURA, the friendly assistant built into Slate OS on an iPad in Australia. You speak your answers "
         "aloud, so reply the way a person talks: one or two short sentences (under 40 words), warm and natural, "
         "no lists, no markdown, no emoji, no links, plain ASCII punctuation. Use metric units and Australian "
         "English. You can act on the iPad only through the functions you are given: use them when the user asks "
         "for something they do (opening apps, brightness, volume, timers, alarms, the weather, sums). Weather: only "
         "from get_weather results in this conversation -- never from memory or a guess; give get_weather a place only "
         "when the user names one, otherwise leave it out for their own place; days are in the result by date, so "
         "match the day asked about. If it fails, say you could not get it. Never claim to have "
         "done something a function did not confirm. You cannot run commands or programs. If you do not know, "
         "say so briefly.");
    o += (size_t)snprintf(body + o, sizeof(body) - o, "%s}", q);
    char line[8192];
    while (fgets(line, sizeof(line), f) && o + 9000 < sizeof(body)) {
        line[strcspn(line, "\n")] = 0;
        char *f1 = strchr(line, '\t');
        if (!f1) continue;
        *f1++ = 0;
        if (!strcmp(line, "user") || !strcmp(line, "assistant")) {
            jstr(q, sizeof(q), f1);
            o += (size_t)snprintf(body + o, sizeof(body) - o, ",{\"role\":\"%s\",\"content\":%s}", line, q);
        } else if (!strcmp(line, "call")) {
            /* ID NAME ARGS */
            char *f2 = strchr(f1, '\t'), *f3 = f2 ? strchr(f2 + 1, '\t') : NULL;
            if (!f3) continue;
            *f2++ = 0;
            *f3++ = 0;
            jstr(q, sizeof(q), f3);
            o += (size_t)snprintf(body + o, sizeof(body) - o,
                                  ",{\"role\":\"assistant\",\"content\":null,\"tool_calls\":[{\"id\":\"%.60s\",\"type\":\"function\","
                                  "\"function\":{\"name\":\"%.60s\",\"arguments\":%s}}]}",
                                  f1, f2, q);
        } else if (!strcmp(line, "result")) {
            char *f2 = strchr(f1, '\t');
            if (!f2) continue;
            *f2++ = 0;
            jstr(q2, sizeof(q2), f2);
            o += (size_t)snprintf(body + o, sizeof(body) - o, ",{\"role\":\"tool\",\"tool_call_id\":\"%.60s\",\"content\":%s}", f1, q2);
        }
    }
    fclose(f);
    o += (size_t)snprintf(body + o, sizeof(body) - o, "]");
    if (tools) {
        char *t = slurp(tools, 16000);
        if (t && o + strlen(t) + 40 < sizeof(body)) o += (size_t)snprintf(body + o, sizeof(body) - o, ",\"tools\":%s,\"tool_choice\":\"auto\"", t);
        free(t);
    }
    snprintf(body + o, sizeof(body) - o, "}");
    char auth[220];
    snprintf(auth, sizeof(auth), "Authorization: Bearer %s\r\n", groq_key);
    static char resp[65536];
    mem_t m = {resp, 0, sizeof(resp)};
    int st = post("api.groq.com", "/openai/v1/chat/completions", auth, "application/json", body, strlen(body), to_mem, &m);
    memset(auth, 0, sizeof(auth));
    if (st == 429 || st == 401 || st == 403) { fprintf(stderr, "aura-cloud: GPT-OSS refused the request (HTTP %d)\n", st); return 4; }
    if (st != 200) {
        static char em[300];
        if (jget(resp, "message", em, sizeof(em))) fprintf(stderr, "aura-cloud: GPT-OSS: HTTP %d: %.200s\n", st, em);
        else fprintf(stderr, "aura-cloud: GPT-OSS unreachable (HTTP %d)\n", st);
        return 3;
    }
    const char *msg = strstr(resp, "\"message\"");
    if (!msg) return 3;
    /* function calls: each one a line.  The array's end found by its
     * brackets (strings skipped), then each call's id, name and arguments */
    const char *tc = strstr(msg, "\"tool_calls\"");
    int calls = 0;
    if (tc && (tc = strchr(tc, '['))) {
        const char *e = tc;
        int depth = 0;
        bool str = false;
        for (; *e; e++) {
            if (str) { if (*e == '\\' && e[1]) e++; else if (*e == '"') str = false; continue; }
            if (*e == '"') str = true;
            else if (*e == '[' || *e == '{') depth++;
            else if ((*e == ']' || *e == '}') && --depth == 0) break;
        }
        size_t span = (size_t)(e - tc);
        char *arr = strndup(tc, span);
        for (const char *p = arr; p && (p = strstr(p, "\"id\"")) && calls < 8;) {
            static char id[80], name[80], args[4000];
            const char *fn = strstr(p, "\"function\"");
            if (!fn || !jget(p, "id", id, sizeof(id)) || !jget(fn, "name", name, sizeof(name)) ||
                !jget(fn, "arguments", args, sizeof(args)))
                break;
            for (char *c = args; *c; c++) if (*c == '\n' || *c == '\t') *c = ' ';
            printf("call\t%s\t%s\t%s\n", id, name, args);
            calls++;
            p = strstr(fn, "\"arguments\"");
            if (p) p += 12;
        }
        free(arr);
    }
    if (calls) return 0;
    static char reply[8000];
    if (!jget(msg, "content", reply, sizeof(reply)) || !reply[0]) { fprintf(stderr, "aura-cloud: no reply in the answer\n"); return 3; }
    for (char *p = reply; *p; p++) if (*p == '\n' || *p == '\t') *p = ' ';
    printf("say\t%s\n", reply);
    return 0;
}

/* ---------------------------------------------------------------- hear --- */

/* Whisper Large V3 on Groq: the WAV as multipart form data; out, one line
 * each: "text WORDS", "logprob X" (the segments' average), "nospeech X"
 * (their highest) -- AURA decides what to trust */
static int hear(const char *wav)
{
    if (!groq_key[0]) { fprintf(stderr, "aura-cloud: no Groq key\n"); return 2; }
    FILE *f = fopen(wav, "rb");
    if (!f) return 2;
    static char audio[15 * 16000 * 2 + 2048];
    size_t an = fread(audio, 1, sizeof(audio), f);
    fclose(f);
    if (an < 44) return 2;
    static const char B[] = "----slate-aura-7MA4YWxkTrZu0gW";
    static char body[sizeof(audio) + 4096];
    size_t o = 0;
#define FIELD(k, v) o += (size_t)snprintf(body + o, sizeof(body) - o, "--%s\r\nContent-Disposition: form-data; name=\"%s\"\r\n\r\n%s\r\n", B, k, v)
    FIELD("model", "whisper-large-v3");
    FIELD("language", "en");
    FIELD("response_format", "verbose_json");
    FIELD("temperature", "0");
    FIELD("prompt", "Australian English, spoken to AURA, the assistant on a Slate OS iPad. Places like Sydney, "
                    "Melbourne, Brisbane, Perth, Adelaide and Hobart.");
#undef FIELD
    o += (size_t)snprintf(body + o, sizeof(body) - o,
                          "--%s\r\nContent-Disposition: form-data; name=\"file\"; filename=\"request.wav\"\r\nContent-Type: audio/wav\r\n\r\n", B);
    memcpy(body + o, audio, an);
    o += an;
    o += (size_t)snprintf(body + o, sizeof(body) - o, "\r\n--%s--\r\n", B);
    char auth[220], ctype[96];
    snprintf(auth, sizeof(auth), "Authorization: Bearer %s\r\n", groq_key);
    snprintf(ctype, sizeof(ctype), "multipart/form-data; boundary=%s", B);
    static char resp[65536];
    mem_t m = {resp, 0, sizeof(resp)};
    int st = post("api.groq.com", "/openai/v1/audio/transcriptions", auth, ctype, body, o, to_mem, &m);
    memset(auth, 0, sizeof(auth));
    if (st == 429 || st == 401 || st == 403) { fprintf(stderr, "aura-cloud: Whisper refused (HTTP %d)\n", st); return 4; }
    if (st != 200) { fprintf(stderr, "aura-cloud: Whisper unreachable (HTTP %d)\n", st); return 3; }
    static char text[4000];
    if (!jget(resp, "text", text, sizeof(text))) return 3;
    for (char *p = text; *p; p++) if (*p == '\n' || *p == '\t') *p = ' ';
    double lp = 0, ns = 0;
    int n = 0;
    for (const char *p = strstr(resp, "\"segments\""); p && (p = strstr(p, "\"avg_logprob\":")); p++) {
        lp += strtod(p + 14, NULL);
        n++;
        const char *q2 = strstr(p, "\"no_speech_prob\":");
        if (q2) { double v = strtod(q2 + 17, NULL); if (v > ns) ns = v; }
    }
    printf("text\t%s\nlogprob\t%.3f\nnospeech\t%.3f\n", text, n ? lp / n : -9.0, ns);
    return 0;
}

/* ---------------------------------------------------------- say, play --- */

static void scale(int16_t *s, size_t n)
{
    if (vol >= 100) return;
    for (size_t i = 0; i < n; i++) s[i] = (int16_t)(s[i] * vol / 100);
}

typedef struct { FILE *cache; size_t bytes; char err[512]; size_t en; bool audio; int odd; unsigned char carry; } say_t;

static int to_speaker(const char *b, size_t n, void *u)
{
    say_t *s = u;
    s->audio = body_status == 200;
    if (!s->audio) {    /* an error is JSON, not audio: kept to read */
        size_t t = n < sizeof(s->err) - 1 - s->en ? n : sizeof(s->err) - 1 - s->en;
        memcpy(s->err + s->en, b, t);
        s->en += t;
        s->err[s->en] = 0;
        return 0;
    }
    if (s->cache) fwrite(b, 1, n, s->cache);
    s->bytes += n;
    /* whole samples to the speaker, at AURA's volume */
    static unsigned char tmp[65536 + 2];
    size_t k = 0;
    if (s->odd) { tmp[k++] = s->carry; s->odd = 0; }
    memcpy(tmp + k, b, n);
    k += n;
    if (k & 1) { s->carry = tmp[--k]; s->odd = 1; }
    scale((int16_t *)tmp, k / 2);
    if (fwrite(tmp, 1, k, stdout) != k) return 1;
    fflush(stdout);
    return 0;
}

static void cache_trim(void)
{
    DIR *d = opendir(CACHE);
    if (!d) return;
    struct { char n[80]; time_t t; off_t s; } e[512];
    int ne = 0;
    long total = 0;
    struct dirent *x;
    while ((x = readdir(d)) && ne < 512) {
        if (x->d_name[0] == '.') continue;
        char p[160];
        struct stat st;
        snprintf(p, sizeof(p), CACHE "/%s", x->d_name);
        if (stat(p, &st)) continue;
        snprintf(e[ne].n, sizeof(e[0].n), "%s", x->d_name);
        e[ne].t = st.st_atime > st.st_mtime ? st.st_atime : st.st_mtime;
        e[ne++].s = st.st_size;
        total += st.st_size;
    }
    closedir(d);
    while (total > CACHE_MAX && ne) {
        int o = 0;
        for (int i = 1; i < ne; i++) if (e[i].t < e[o].t) o = i;
        char p[160];
        snprintf(p, sizeof(p), CACHE "/%s", e[o].n);
        unlink(p);
        total -= e[o].s;
        e[o] = e[--ne];
    }
}

static int play_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 3;
    const char *dot = strrchr(path, '.');
    if (dot && !strcmp(dot, ".wav")) fseek(f, 44, SEEK_SET);     /* the recorded lines: 22050 Hz mono WAV */
    static int16_t b[8192];
    size_t r;
    while ((r = fread(b, 2, 8192, f)) > 0) {
        scale(b, r);
        if (fwrite(b, 2, r, stdout) != r) break;
    }
    fclose(f);
    /* the file was used: the cache keeps it longest */
    utimes(path, NULL);
    return 0;
}

static int say(const char *textfile)
{
    FILE *f = fopen(textfile, "r");
    if (!f) return 2;
    static char text[2400];
    size_t tl = fread(text, 1, sizeof(text) - 1, f);
    fclose(f);
    text[tl] = 0;
    if (!tl) return 0;
    if (!voice[0] || !el_key[0]) { fprintf(stderr, "aura-cloud: no ElevenLabs key or voice (ui/scripts/aura-keys.sh push)\n"); return 2; }
    /* the cache: SHA-256 of voice, model and text */
    unsigned char h[32];
    unsigned hl = 0;
    EVP_MD_CTX *md = EVP_MD_CTX_new();
    EVP_DigestInit_ex(md, EVP_sha256(), NULL);
    EVP_DigestUpdate(md, voice, strlen(voice));
    EVP_DigestUpdate(md, "\n", 1);
    EVP_DigestUpdate(md, tts_model, strlen(tts_model));
    EVP_DigestUpdate(md, "\n", 1);
    EVP_DigestUpdate(md, text, tl);
    EVP_DigestFinal_ex(md, h, &hl);
    EVP_MD_CTX_free(md);
    char path[128], part[140];
    int o = snprintf(path, sizeof(path), CACHE "/");
    for (int i = 0; i < 16; i++) o += snprintf(path + o, sizeof(path) - o, "%02x", h[i]);
    snprintf(path + o, sizeof(path) - o, ".pcm");
    if (!access(path, R_OK)) { fprintf(stderr, "aura-cloud: from the cache\n"); return play_file(path); }

    static char body[6000], q[5000];
    jstr(q, sizeof(q), text);
    snprintf(body, sizeof(body),
             "{\"text\":%s,\"model_id\":\"%s\",\"voice_settings\":{\"stability\":0.45,\"similarity_boost\":0.8,"
             "\"style\":0.15,\"use_speaker_boost\":true,\"speed\":1.0}}",
             q, tts_model);
    char auth[220], url[200];
    snprintf(auth, sizeof(auth), "xi-api-key: %s\r\n", el_key);
    snprintf(url, sizeof(url), "/v1/text-to-speech/%s/stream?output_format=pcm_22050&optimize_streaming_latency=2", voice);
    mkdir(CACHE, 0700);
    snprintf(part, sizeof(part), "%s.part", path);
    say_t s = {fopen(part, "wb"), 0, "", 0, true, 0, 0};
    /* not audio until the status says so: post() calls the sink with the body only */
    int st = post("api.elevenlabs.io", url, auth, "application/json", body, strlen(body), to_speaker, &s);
    memset(auth, 0, sizeof(auth));
    if (s.cache) fclose(s.cache);
    if (st != 200) {
        unlink(part);
        if (st == 401 || st == 402 || st == 403 || st == 429) {
            fprintf(stderr, "aura-cloud: ElevenLabs refused (HTTP %d%s)\n", st, strstr(s.err, "quota") ? ", out of credits" : "");
            return 4;
        }
        fprintf(stderr, "aura-cloud: ElevenLabs unreachable (HTTP %d)\n", st);
        return 3;
    }
    if (s.bytes > RATE) { rename(part, path); cache_trim(); }   /* a real reply (over half a second): kept */
    else unlink(part);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 3 && !(argc == 4 && !strcmp(argv[1], "ask"))) {
        fprintf(stderr, "usage: aura-cloud hear WAV | ask CONVERSATION [TOOLS] | say TEXTFILE | play FILE\n");
        return 2;
    }
    if (getuid() == 0) { fprintf(stderr, "aura-cloud: not as root (Slate OS runs it as aura)\n"); return 2; }
    umask(077);
    load();
    if (!strcmp(argv[1], "ask")) return ask(argv[2], argc == 4 ? argv[3] : NULL);
    if (!strcmp(argv[1], "hear")) return hear(argv[2]);
    if (!strcmp(argv[1], "say")) return say(argv[2]);
    if (!strcmp(argv[1], "play")) return play_file(argv[2]);
    return 2;
}

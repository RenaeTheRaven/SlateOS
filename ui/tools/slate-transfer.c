/*
 * slate-transfer -- the Wi-Fi transfer page: pictures from a phone or a
 * computer on the same network, into the wallpaper library.
 *
 *   SLATE_PIN=123456 slate-transfer PORT DIR
 *
 * Slate OS starts it as the user slate while Settings > Wallpaper > Wi-Fi
 * transfer is open (and ends it when that closes; it also ends itself after
 * 15 minutes).  One connection at a time, plain HTTP/1.0:
 *
 *   GET  /                          the page (asks for the PIN on the iPad's screen)
 *   POST /upload?pin=PIN&name=NAME  the file as the body, 20 MB at most
 *
 * A file is kept only if the PIN is right (five wrong ones and each answer
 * waits), its name ends .png/.jpg/.jpeg/.bmp, and its first bytes say it is
 * one -- it is decoded later, by slate-image, also not as root.  Names are
 * reduced to A-Z a-z 0-9 . _ - and never overwrite.
 */
#include <errno.h>
#include <stdbool.h>
#include <strings.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define MAX_BODY (20u << 20)
#define IDLE_S (15 * 60)

static const char PAGE[] =
    "<!doctype html><html><head><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>Slate OS: send pictures</title><style>"
    "body{background:#000;color:#f4f1ff;font:16px system-ui,sans-serif;margin:0;padding:24px;max-width:560px}"
    "h1{font-size:22px;margin:0 0 4px}p{color:#a7a2c6}"
    "input,button{font:inherit;padding:12px;border-radius:10px;border:1px solid #30285a;background:#0f0c19;color:#f4f1ff;width:100%;box-sizing:border-box;margin:6px 0}"
    "button{background:#7c4dff;border:0}li{margin:4px 0}.ok{color:#3fbf6a}.bad{color:#e5484d}"
    "</style></head><body><h1>Send pictures to Slate OS</h1>"
    "<p>PNG, JPEG or BMP, up to 20 MB each. They go to the iPad's wallpaper library.</p>"
    "<label>PIN, as shown on the iPad<input id=pin inputmode=numeric maxlength=6 autocomplete=off></label>"
    "<input id=f type=file accept='.png,.jpg,.jpeg,.bmp,image/png,image/jpeg,image/bmp' multiple>"
    "<button id=go>Send</button><ul id=log></ul><script>"
    "const $=i=>document.getElementById(i);"
    "$('go').onclick=async()=>{for(const f of $('f').files){const li=document.createElement('li');li.textContent=f.name+': sending...';$('log').append(li);"
    "try{const r=await fetch('/upload?pin='+encodeURIComponent($('pin').value)+'&name='+encodeURIComponent(f.name),{method:'POST',body:f});"
    "const t=await r.text();li.textContent=f.name+': '+t;li.className=r.ok?'ok':'bad'}catch(e){li.textContent=f.name+': '+e;li.className='bad'}}};"
    "</script></body></html>";

static int wrong;

static void reply(int c, int code, const char *type, const char *body, size_t len)
{
    char h[256];
    const char *msg = code == 200 ? "OK" : code == 403 ? "Forbidden" : code == 413 ? "Too Large" : code == 404 ? "Not Found" : "Bad Request";
    int n = snprintf(h, sizeof(h),
                     "HTTP/1.0 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\n"
                     "X-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n",
                     code, msg, type, len);
    if (write(c, h, n) < 0) return;
    if (write(c, body, len) < 0) return;
}

static void text(int c, int code, const char *t) { reply(c, code, "text/plain; charset=utf-8", t, strlen(t)); }

/* %xx and + in a query value */
static void unescape(const char *in, char *out, size_t len)
{
    size_t o = 0;
    for (; *in && *in != '&' && o + 1 < len; in++) {
        if (*in == '%' && in[1] && in[2]) {
            unsigned v;
            if (sscanf(in + 1, "%2x", &v) == 1) { out[o++] = (char)v; in += 2; continue; }
        }
        out[o++] = *in == '+' ? ' ' : *in;
    }
    out[o] = 0;
}

static bool param(const char *q, const char *key, char *out, size_t len)
{
    size_t k = strlen(key);
    for (const char *p = q; p && *p; p = strchr(p, '&'), p = p ? p + 1 : NULL)
        if (!strncmp(p, key, k) && p[k] == '=') { unescape(p + k + 1, out, len); return true; }
    return false;
}

/* a safe name with a picture's extension, or false */
static bool clean_name(const char *in, char *out, size_t len)
{
    const char *b = strrchr(in, '/');
    b = b ? b + 1 : in;
    size_t o = 0;
    for (; *b && o + 1 < len && o < 64; b++) {
        char c = *b;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')
            out[o++] = c;
        else if (o && out[o - 1] != '_') out[o++] = '_';
    }
    out[o] = 0;
    while (out[0] == '.') memmove(out, out + 1, strlen(out));
    const char *e = strrchr(out, '.');
    if (!e || !out[0]) return false;
    return !strcasecmp(e, ".png") || !strcasecmp(e, ".jpg") || !strcasecmp(e, ".jpeg") || !strcasecmp(e, ".bmp");
}

static bool picture(const unsigned char *b, size_t n)
{
    return (n >= 8 && !memcmp(b, "\x89PNG\r\n\x1a\n", 8)) || (n >= 3 && b[0] == 0xff && b[1] == 0xd8 && b[2] == 0xff) ||
           (n >= 26 && b[0] == 'B' && b[1] == 'M');
}

static void handle(int c, const char *dir, const char *pin)
{
    char req[8192];
    size_t n = 0;
    char *end = NULL;
    while (n < sizeof(req) - 1) {
        ssize_t r = read(c, req + n, sizeof(req) - 1 - n);
        if (r <= 0) return;
        n += (size_t)r;
        req[n] = 0;
        if ((end = strstr(req, "\r\n\r\n"))) break;
    }
    if (!end) { text(c, 400, "bad request"); return; }
    char method[8], path[2048];
    if (sscanf(req, "%7s %2047s", method, path) != 2) { text(c, 400, "bad request"); return; }
    if (!strcmp(method, "GET") && (!strcmp(path, "/") || !strncmp(path, "/?", 2))) {
        reply(c, 200, "text/html; charset=utf-8", PAGE, sizeof(PAGE) - 1);
        return;
    }
    if (strcmp(method, "POST") || strncmp(path, "/upload?", 8)) { text(c, 404, "not here"); return; }

    char got[16] = "", raw[256] = "", name[80];
    param(path + 8, "pin", got, sizeof(got));
    if (wrong >= 5) sleep(2);
    /* every byte compared, whatever the first wrong one */
    unsigned diff = strlen(got) != strlen(pin);
    for (size_t i = 0; pin[i]; i++) diff |= (unsigned)(got[i] ^ pin[i]);
    if (diff) { wrong++; text(c, 403, "wrong PIN"); return; }
    wrong = 0;
    if (!param(path + 8, "name", raw, sizeof(raw)) || !clean_name(raw, name, sizeof(name))) {
        text(c, 400, "only .png, .jpg, .jpeg and .bmp");
        return;
    }
    long len = -1;
    for (char *h = strstr(req, "\r\n"); h && h < end; h = strstr(h + 2, "\r\n"))
        if (!strncasecmp(h + 2, "Content-Length:", 15)) len = strtol(h + 17, NULL, 10);
    if (len <= 0) { text(c, 400, "no Content-Length"); return; }
    if ((unsigned long)len > MAX_BODY) { text(c, 413, "larger than 20 MB"); return; }

    char part[512], final[512];
    snprintf(part, sizeof(part), "%s/.part-%d", dir, (int)getpid());
    int fd = open(part, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
    if (fd < 0) { text(c, 400, "cannot save"); return; }
    size_t have = n - (size_t)(end + 4 - req), total = 0;
    unsigned char head[32];
    size_t hn = 0;
    const unsigned char *body = (const unsigned char *)end + 4;
    for (;;) {
        if (have) {
            if (hn < sizeof(head)) { size_t t = have < sizeof(head) - hn ? have : sizeof(head) - hn; memcpy(head + hn, body, t); hn += t; }
            if (total + have > (size_t)len) have = (size_t)len - total;
            if (write(fd, body, have) != (ssize_t)have) break;
            total += have;
        }
        if (total >= (size_t)len) break;
        static unsigned char buf[65536];
        ssize_t r = read(c, buf, sizeof(buf));
        if (r <= 0) break;
        body = buf;
        have = (size_t)r;
    }
    close(fd);
    if (total != (size_t)len || !picture(head, hn)) {
        unlink(part);
        text(c, 400, total != (size_t)len ? "incomplete" : "not a PNG, JPEG or BMP");
        return;
    }
    /* never over another: name, name-2, name-3 ... */
    snprintf(final, sizeof(final), "%s/%s", dir, name);
    char *dot = strrchr(name, '.');
    for (int i = 2; access(final, F_OK) == 0 && i < 1000; i++)
        snprintf(final, sizeof(final), "%s/%.*s-%d%s", dir, (int)(dot - name), name, i, dot);
    if (rename(part, final) != 0) { unlink(part); text(c, 400, "cannot save"); return; }
    printf("slate-transfer: received %s (%zu bytes)\n", strrchr(final, '/') + 1, total);
    fflush(stdout);
    text(c, 200, "saved to the wallpaper library");
}

int main(int argc, char **argv)
{
    const char *pin = getenv("SLATE_PIN");
    if (argc != 3 || !pin || strlen(pin) < 6) { fprintf(stderr, "usage: SLATE_PIN=NNNNNN slate-transfer PORT DIR\n"); return 2; }
    if (getuid() == 0) { fprintf(stderr, "slate-transfer: not as root\n"); return 2; }
    signal(SIGPIPE, SIG_IGN);
    int s = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0), one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)atoi(argv[1]));
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, (struct sockaddr *)&a, sizeof(a)) || listen(s, 4)) { perror("slate-transfer"); return 1; }
    printf("slate-transfer: listening on port %s\n", argv[1]);
    fflush(stdout);
    alarm(IDLE_S);
    for (;;) {
        int c = accept4(s, NULL, NULL, SOCK_CLOEXEC);
        if (c < 0) { if (errno == EINTR) continue; break; }
        struct timeval tv = {15, 0};
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        handle(c, argv[2], pin);
        close(c);
        alarm(IDLE_S);
    }
    return 0;
}

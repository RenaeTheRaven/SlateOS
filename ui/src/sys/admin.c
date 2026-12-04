/* The administrator password: Argon2id (Monocypher), salted (sys/admin.h). */
#include "sys/admin.h"

#include "monocypher.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* 16 MiB, 3 passes: about a second on the iPad 2's A5, which is the point */
#define ARGON_KIB 16384
#define ARGON_PASSES 3
#define FAILS ADMIN_RUN "/admin.fails"

static void hex(const uint8_t *b, int n, char *out)
{
    for (int i = 0; i < n; i++) sprintf(out + 2 * i, "%02x", b[i]);
}

static int unhex(const char *s, uint8_t *b, int n)
{
    for (int i = 0; i < n; i++) {
        unsigned v;
        if (sscanf(s + 2 * i, "%2x", &v) != 1) return -1;
        b[i] = (uint8_t)v;
    }
    return s[2 * n] == 0 || s[2 * n] == ' ' || s[2 * n] == '\n' ? 0 : -1;
}

static int argon(const char *pw, const uint8_t salt[16], unsigned kib, unsigned passes, uint8_t out[32])
{
    if (kib < 8 || kib > 65536 || passes < 1 || passes > 16) return -1;
    void *work = malloc((size_t)kib * 1024);
    if (!work) return -1;
    crypto_argon2_config c = {CRYPTO_ARGON2_ID, kib, passes, 1};
    crypto_argon2_inputs in = {(const uint8_t *)pw, salt, (uint32_t)strlen(pw), 16};
    crypto_argon2(out, 32, work, c, in, crypto_argon2_no_extras);
    crypto_wipe(work, (size_t)kib * 1024);
    free(work);
    return 0;
}

static long now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_BOOTTIME, &t);
    return t.tv_sec;
}

static void run_dir(void)
{
    mkdir("/run/slate", 0700);
    chmod("/run/slate", 0700);
}

/* the file's two lines */
typedef struct { unsigned kib, passes; uint8_t salt[16], hash[32]; char shadow[160]; bool ok; } rec_t;

static rec_t load(void)
{
    rec_t r = {0};
    FILE *f = fopen(ADMIN_FILE, "r");
    if (!f) return r;
    char line[320], salt[40], hash[72];
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "argon2id m=%u t=%u salt=%39s hash=%71s", &r.kib, &r.passes, salt, hash) == 4)
            r.ok = unhex(salt, r.salt, 16) == 0 && unhex(hash, r.hash, 32) == 0;
        else if (!strncmp(line, "shadow=", 7)) {
            snprintf(r.shadow, sizeof(r.shadow), "%s", line + 7);
            r.shadow[strcspn(r.shadow, "\r\n")] = 0;
        }
    }
    fclose(f);
    return r;
}

bool admin_is_set(void) { return load().ok; }

/* root's line of /etc/shadow, password field set to field */
static int set_root_shadow(const char *field)
{
    if (strpbrk(field, ":\n")) return -1;
    FILE *in = fopen("/etc/shadow", "r");
    if (!in) return -1;
    FILE *out = fopen("/etc/shadow.slate", "w");
    if (!out) { fclose(in); return -1; }
    fchmod(fileno(out), 0640);
    char line[512];
    bool done = false;
    while (fgets(line, sizeof(line), in)) {
        if (!strncmp(line, "root:", 5)) {
            char *rest = strchr(line + 5, ':');
            fprintf(out, "root:%s%s", field, rest ? rest : ":0:::::\n");
            done = true;
        } else {
            fputs(line, out);
        }
    }
    if (!done) fprintf(out, "root:%s:0:::::\n", field);
    fclose(in);
    if (fclose(out) != 0) { unlink("/etc/shadow.slate"); return -1; }
    return rename("/etc/shadow.slate", "/etc/shadow");
}

/* SHA-512 crypt of pw, by busybox cryptpw (the password on a pipe, not in
 * its arguments) */
static int sha512_crypt(const char *pw, char *out, int len)
{
    run_dir();
    const char *tmp = ADMIN_RUN "/.crypt";
    unlink(tmp);
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "umask 077; exec cryptpw -P 0 -m sha512 > %s", tmp);
    FILE *p = popen(cmd, "w");
    if (!p) return -1;
    fputs(pw, p);
    if (pclose(p) != 0) { unlink(tmp); return -1; }
    FILE *f = fopen(tmp, "r");
    if (!f) return -1;
    char *ok = fgets(out, len, f);
    fclose(f);
    unlink(tmp);
    if (!ok) return -1;
    out[strcspn(out, "\r\n")] = 0;
    return strncmp(out, "$6$", 3) == 0 ? 0 : -1;
}

int admin_set(const char *pw, char *why, int len)
{
    if (strlen(pw) < ADMIN_MIN_LEN) { snprintf(why, len, "At least %d characters", ADMIN_MIN_LEN); return -1; }
    if (strlen(pw) > 128 || strchr(pw, '\n')) { snprintf(why, len, "Too long, or a line break in it"); return -1; }
    uint8_t salt[16], h[32];
    if (getrandom(salt, sizeof(salt), 0) != sizeof(salt)) { snprintf(why, len, "No randomness"); return -1; }
    if (argon(pw, salt, ARGON_KIB, ARGON_PASSES, h) != 0) { snprintf(why, len, "Out of memory"); return -1; }
    char shadow[160];
    if (sha512_crypt(pw, shadow, sizeof(shadow)) != 0) { snprintf(why, len, "cryptpw failed"); return -1; }
    mkdir("/etc/slate", 0755);
    const char *tmp = ADMIN_FILE ".new";
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) { snprintf(why, len, "Cannot write %s", ADMIN_FILE); return -1; }
    char hs[33], hh[65];
    hex(salt, 16, hs);
    hex(h, 32, hh);
    crypto_wipe(h, sizeof(h));
    dprintf(fd, "# Slate OS administrator -- salted hashes, never the password (docs/SECURITY.md)\n"
                "argon2id m=%u t=%u salt=%s hash=%s\nshadow=%s\n",
            ARGON_KIB, ARGON_PASSES, hs, hh, shadow);
    if (fsync(fd) != 0 || close(fd) != 0 || rename(tmp, ADMIN_FILE) != 0) {
        unlink(tmp);
        snprintf(why, len, "Cannot write %s", ADMIN_FILE);
        return -1;
    }
    if (set_root_shadow(shadow) != 0) { snprintf(why, len, "Saved, but /etc/shadow was not updated"); return -1; }
    unlink(FAILS);
    return 0;
}

static void fails_get(int *n, long *until)
{
    *n = 0;
    *until = 0;
    FILE *f = fopen(FAILS, "r");
    if (!f) return;
    if (fscanf(f, "%d %ld", n, until) != 2) { *n = 0; *until = 0; }
    fclose(f);
}

static void fails_put(int n, long until)
{
    run_dir();
    FILE *f = fopen(FAILS, "w");
    if (!f) return;
    fprintf(f, "%d %ld\n", n, until);
    fclose(f);
}

int admin_wait_left(void)
{
    int n;
    long until;
    fails_get(&n, &until);
    long left = until - now_s();
    return left > 0 ? (int)left : 0;
}

admin_check_t admin_check(const char *pw, int *wait_s)
{
    if (wait_s) *wait_s = 0;
    rec_t r = load();
    if (!r.ok) return ADMIN_NONE;
    int left = admin_wait_left();
    if (left > 0) { if (wait_s) *wait_s = left; return ADMIN_WAIT; }
    uint8_t h[32];
    if (argon(pw, r.salt, r.kib, r.passes, h) != 0) return ADMIN_ERROR;
    bool ok = crypto_verify32(h, r.hash) == 0;
    crypto_wipe(h, sizeof(h));
    if (ok) { unlink(FAILS); return ADMIN_OK; }
    int n;
    long until;
    fails_get(&n, &until);
    n++;
    static const int delay[] = {0, 0, 5, 15, 30, 60, 120, 300};
    int d = delay[n - 1 < 7 ? n - 1 : 7];
    fails_put(n, now_s() + d);
    if (wait_s) *wait_s = d;
    return ADMIN_WRONG;
}

int admin_clear(void)
{
    if (unlink(ADMIN_FILE) != 0 && errno != ENOENT) return -1;
    unlink(FAILS);
    return set_root_shadow("*");
}

int admin_apply_shadow(void)
{
    rec_t r = load();
    return set_root_shadow(r.ok && !strncmp(r.shadow, "$6$", 3) ? r.shadow : "*");
}

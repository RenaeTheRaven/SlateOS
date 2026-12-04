/*
 * slate-verify -- is FILE signed by one of the trusted keys?
 *
 *   slate-verify KEYDIR FILE SIGFILE
 *
 * KEYDIR holds the Store's trusted public keys, one *.pub file each: 64 hex
 * digits (an Ed25519 public key, 32 bytes).  SIGFILE is 128 hex digits (a
 * 64-byte Ed25519 signature, RFC 8032 -- what `openssl pkeyutl -sign -rawin`
 * makes from an ed25519 key).  Exit 0 and the key's name on stdout if one
 * key verifies it; 1 if none does; 2 on a usage or I/O error.
 *
 * Ed25519 is Monocypher's (CC0 / BSD-2), fetched pinned by
 * scripts/fetch-monocypher.sh; nothing else is linked.
 */
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "monocypher-ed25519.h"

#define MAX_FILE (16u << 20)

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* exactly n bytes of hex, whitespace around it allowed */
static int read_hex(const char *path, uint8_t *out, size_t n)
{
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char buf[512];
    size_t len = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[len] = 0;
    size_t k = 0;
    for (size_t i = 0; buf[i]; i++) {
        if (buf[i] == ' ' || buf[i] == '\n' || buf[i] == '\r' || buf[i] == '\t') continue;
        if (k >= 2 * n) return -1;
        int v = hexval(buf[i]);
        if (v < 0) return -1;
        if (k % 2 == 0) out[k / 2] = (uint8_t)(v << 4); else out[k / 2] |= (uint8_t)v;
        k++;
    }
    return k == 2 * n ? 0 : -1;
}

int main(int argc, char **argv)
{
    if (argc != 4) {
        fprintf(stderr, "usage: slate-verify KEYDIR FILE SIGFILE\n");
        return 2;
    }
    uint8_t sig[64];
    if (read_hex(argv[3], sig, 64) != 0) { fprintf(stderr, "slate-verify: %s is not a signature\n", argv[3]); return 2; }
    FILE *f = fopen(argv[2], "rb");
    if (!f) { perror(argv[2]); return 2; }
    uint8_t *msg = malloc(MAX_FILE);
    size_t len = msg ? fread(msg, 1, MAX_FILE, f) : 0;
    int more = fgetc(f) != EOF;
    fclose(f);
    if (!msg || more) { fprintf(stderr, "slate-verify: %s is too large\n", argv[2]); return 2; }
    DIR *d = opendir(argv[1]);
    if (!d) { perror(argv[1]); return 2; }
    struct dirent *e;
    int ok = 0;
    while (!ok && (e = readdir(d))) {
        size_t n = strlen(e->d_name);
        if (n < 5 || strcmp(e->d_name + n - 4, ".pub")) continue;
        char p[1024];
        snprintf(p, sizeof(p), "%s/%s", argv[1], e->d_name);
        uint8_t pk[32];
        if (read_hex(p, pk, 32) != 0) { fprintf(stderr, "slate-verify: %s is not a key -- skipped\n", p); continue; }
        if (crypto_ed25519_check(sig, pk, msg, len) == 0) { printf("%.*s\n", (int)(n - 4), e->d_name); ok = 1; }
    }
    closedir(d);
    free(msg);
    if (!ok) fprintf(stderr, "slate-verify: %s: no trusted key signed it\n", argv[2]);
    return ok ? 0 : 1;
}

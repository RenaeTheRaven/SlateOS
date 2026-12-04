/*
 * slate-admin -- Slate OS's administrator password, from a shell
 * (docs/SECURITY.md).  Root only: /etc/slate/admin is root's, 0600.
 *
 *   slate-admin status        set or not, and any wait after wrong tries
 *   slate-admin set           a new password (asked twice; or two lines on stdin)
 *   slate-admin check         asks for it; exit 0 if right
 *   slate-admin reset --yes   recovery: no administrator any more (the next
 *                             privileged action asks for a new one)
 *   slate-admin apply-shadow  root's /etc/shadow entry from the file (at boot)
 */
#include "sys/admin.h"

#include <stdio.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

static int ask(const char *prompt, char *buf, int len)
{
    struct termios t, quiet;
    bool tty = isatty(0) && tcgetattr(0, &t) == 0;
    if (tty) {
        fprintf(stderr, "%s", prompt);
        quiet = t;
        quiet.c_lflag &= ~(tcflag_t)ECHO;
        tcsetattr(0, TCSAFLUSH, &quiet);
    }
    char *ok = fgets(buf, len, stdin);
    if (tty) { tcsetattr(0, TCSAFLUSH, &t); fprintf(stderr, "\n"); }
    if (!ok) return -1;
    buf[strcspn(buf, "\r\n")] = 0;
    return 0;
}

int main(int argc, char **argv)
{
    const char *c = argc > 1 ? argv[1] : "";
    if (geteuid() != 0) { fprintf(stderr, "slate-admin: root only\n"); return 2; }
    if (!strcmp(c, "status")) {
        printf("administrator: %s\n", admin_is_set() ? "set" : "not set");
        int w = admin_wait_left();
        if (w) printf("wrong tries: next allowed in %d s\n", w);
        return 0;
    }
    if (!strcmp(c, "set")) {
        char a[160], b[160], why[96];
        if (ask("New administrator password: ", a, sizeof(a)) || ask("Again: ", b, sizeof(b))) return 1;
        if (strcmp(a, b)) { fprintf(stderr, "slate-admin: they differ\n"); return 1; }
        int r = admin_set(a, why, sizeof(why));
        memset(a, 0, sizeof(a));
        memset(b, 0, sizeof(b));
        if (r) { fprintf(stderr, "slate-admin: %s\n", why); return 1; }
        printf("administrator password set\n");
        return 0;
    }
    if (!strcmp(c, "check")) {
        char a[160];
        if (ask("Administrator password: ", a, sizeof(a))) return 1;
        int w;
        admin_check_t r = admin_check(a, &w);
        memset(a, 0, sizeof(a));
        if (r == ADMIN_OK) { printf("right\n"); return 0; }
        if (r == ADMIN_NONE) printf("no administrator is set\n");
        else if (r == ADMIN_WAIT) printf("too many wrong tries: wait %d s\n", w);
        else printf("wrong%s\n", w ? " (the next try waits)" : "");
        return 1;
    }
    if (!strcmp(c, "reset")) {
        if (argc < 3 || strcmp(argv[2], "--yes")) { fprintf(stderr, "slate-admin: reset --yes\n"); return 2; }
        if (admin_clear()) { perror("slate-admin: reset"); return 1; }
        printf("administrator removed: the next privileged action asks for a new password\n");
        return 0;
    }
    if (!strcmp(c, "apply-shadow")) return admin_apply_shadow() ? 1 : 0;
    fprintf(stderr, "usage: slate-admin status | set | check | reset --yes | apply-shadow\n");
    return 2;
}

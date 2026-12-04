/* slate-runas UID GID GROUP,GROUP,... PROG ARGS -- what Slate OS does for an
 * app (sys/proc.c: setgroups, setgid, setuid, no root to go back to,
 * no_new_privs), for running one inside another root (the web runtime's). */
#include <grp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <unistd.h>
int main(int argc, char **argv)
{
    if (argc < 5) { fprintf(stderr, "usage: slate-runas UID GID G,G,.. PROG ARGS\n"); return 2; }
    uid_t u = (uid_t)atoi(argv[1]); gid_t g = (gid_t)atoi(argv[2]), gs[16]; int n = 0;
    for (char *s = strtok(argv[3], ","); s && n < 16; s = strtok(NULL, ",")) gs[n++] = (gid_t)atoi(s);
    if (!u || setgroups(n, gs) || setgid(g) || setuid(u) || setuid(0) == 0 || prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) {
        perror("slate-runas"); return 1;
    }
    execvp(argv[4], argv + 4);
    perror("slate-runas: exec");
    return 127;
}

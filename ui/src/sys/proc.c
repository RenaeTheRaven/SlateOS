#include <grp.h>
#include <sys/prctl.h>
#include "sys/proc.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAX_JOBS 8
#define OUT_MAX (16 * 1024)

typedef struct {
    pid_t pid;
    int fd;
    char *out;
    int len;
    proc_done_cb done;
    proc_line_cb line;          /* each line as it comes, instead of collecting them */
    void *user;
} job_t;

static job_t jobs[MAX_JOBS];

int proc_run(const char *cmd, proc_done_cb done, void *user)
{
    return proc_run_pid(cmd, done, user, NULL);
}

int proc_run_pid(const char *cmd, proc_done_cb done, void *user, int *pid_out)
{
    return proc_run_as(cmd, NULL, done, user, pid_out);
}

/* the user's line of /etc/passwd: uid, gid, home */
static bool passwd_of(const char *name, unsigned *uid, unsigned *gid, char *home, int len)
{
    FILE *f = fopen("/etc/passwd", "r");
    if (!f) return false;
    char line[256];
    bool found = false;
    size_t n = strlen(name);
    while (!found && fgets(line, sizeof(line), f)) {
        if (strncmp(line, name, n) || line[n] != ':') continue;
        char h[128];
        found = sscanf(line + n, ":%*[^:]:%u:%u:%*[^:]:%127[^:]", uid, gid, h) == 3;
        if (found) snprintf(home, len, "%s", h);
    }
    fclose(f);
    return found;
}

static bool gid_of(const char *name, unsigned *gid)
{
    FILE *f = fopen("/etc/group", "r");
    if (!f) return false;
    char line[256];
    bool found = false;
    size_t n = strlen(name);
    while (!found && fgets(line, sizeof(line), f))
        if (!strncmp(line, name, n) && line[n] == ':') found = sscanf(line + n, ":%*[^:]:%u", gid) == 1;
    fclose(f);
    return found;
}

bool proc_app_cred(proc_cred_t *c)
{
    memset(c, 0, sizeof(*c));
    if (!passwd_of("slate", &c->uid, &c->gid, c->home, sizeof(c->home)) || c->uid == 0 || c->gid == 0) return false;
    static const char *const g[] = {"video", "input", "audio"};
    c->groups[c->ngroups++] = c->gid;
    for (unsigned i = 0; i < sizeof(g) / sizeof(g[0]); i++) {
        unsigned id;
        if (gid_of(g[i], &id) && id != 0) c->groups[c->ngroups++] = id;
    }
    return true;
}

bool proc_aura_cred(proc_cred_t *c)
{
    memset(c, 0, sizeof(*c));
    if (!passwd_of("aura", &c->uid, &c->gid, c->home, sizeof(c->home)) || c->uid == 0 || c->gid == 0) return false;
    c->groups[c->ngroups++] = c->gid;
    unsigned id;
    if (gid_of("audio", &id) && id != 0) c->groups[c->ngroups++] = id;
    return true;
}

int proc_run_as(const char *cmd, const proc_cred_t *cred, proc_done_cb done, void *user, int *pid_out)
{
    job_t *j = NULL;
    for (int i = 0; i < MAX_JOBS; i++)
        if (!jobs[i].pid) { j = &jobs[i]; break; }
    if (!j) return -1;
    int p[2];
    if (pipe2(p, O_CLOEXEC) < 0) return -1;
    pid_t pid = fork();
    if (pid < 0) { close(p[0]); close(p[1]); return -1; }
    if (pid == 0) {
        dup2(p[1], 1);
        dup2(p[1], 2);
        int null = open("/dev/null", O_RDONLY);
        if (null >= 0) dup2(null, 0);
        setsid();
        signal(SIGPIPE, SIG_DFL);
        if (cred) {
            gid_t gs[8];
            for (int i = 0; i < cred->ngroups && i < 8; i++) gs[i] = cred->groups[i];
            if (setgroups(cred->ngroups, gs) || setgid(cred->gid) || setuid(cred->uid) || getuid() != cred->uid ||
                geteuid() != cred->uid || setuid(0) == 0 || prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0))
                _exit(126);
            setenv("HOME", cred->home, 1);
            setenv("USER", cred->uid == 980 ? "aura" : "slate", 1);
            setenv("LOGNAME", cred->uid == 980 ? "aura" : "slate", 1);
            if (cred->data[0]) setenv("SLATE_DATA", cred->data, 1);
            setenv("PATH", "/usr/local/bin:/usr/bin:/bin", 1);
            if (chdir(cred->home)) { /* the command cd's itself */ }
        }
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
    close(p[1]);
    fcntl(p[0], F_SETFL, O_NONBLOCK);
    j->pid = pid;
    j->fd = p[0];
    j->out = malloc(OUT_MAX + 1);
    j->len = 0;
    j->done = done;
    j->user = user;
    if (pid_out) *pid_out = pid;
    return 0;
}

int proc_running(void)
{
    int n = 0;
    for (int i = 0; i < MAX_JOBS; i++) n += jobs[i].pid != 0;
    return n;
}

int proc_fds(int *fds, int max)
{
    int n = 0;
    for (int i = 0; i < MAX_JOBS && n < max; i++)
        if (jobs[i].pid && jobs[i].fd >= 0) fds[n++] = jobs[i].fd;
    return n;
}

void proc_poll(void)
{
    for (int i = 0; i < MAX_JOBS; i++) {
        job_t *j = &jobs[i];
        if (!j->pid) continue;
        while (j->fd >= 0) {
            char buf[1024];
            ssize_t r = read(j->fd, buf, sizeof(buf));
            if (r > 0 && j->line) {
                /* whole lines out, the rest kept for the next read */
                int room = OUT_MAX - j->len;
                int c = r < room ? (int)r : room;
                memcpy(j->out + j->len, buf, c);
                j->len += c;
                char *nl;
                while ((nl = memchr(j->out, '\n', j->len))) {
                    *nl = 0;
                    j->line(j->out, j->user);
                    int used = (int)(nl - j->out) + 1;
                    memmove(j->out, nl + 1, j->len - used);
                    j->len -= used;
                }
                if (j->len >= OUT_MAX) j->len = 0;
                continue;
            }
            if (r > 0) {
                int room = OUT_MAX - j->len;
                if (room > 0) {
                    int c = r < room ? (int)r : room;
                    memcpy(j->out + j->len, buf, c);
                    j->len += c;
                }
                continue;
            }
            if (r == 0 || (errno != EAGAIN && errno != EINTR)) { close(j->fd); j->fd = -1; }
            break;
        }
        int status;
        if (j->fd < 0 && waitpid(j->pid, &status, WNOHANG) == j->pid) {
            j->out[j->len] = 0;
            int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
            proc_done_cb cb = j->done;
            void *user = j->user;
            char *out = j->out;
            memset(j, 0, sizeof(*j));
            if (cb) cb(code, out, user);
            free(out);
        }
    }
}

static int drop_to(const proc_cred_t *cred)
{
    gid_t gs[8];
    for (int i = 0; i < cred->ngroups && i < 8; i++) gs[i] = cred->groups[i];
    if (setgroups(cred->ngroups, gs) || setgid(cred->gid) || setuid(cred->uid) || getuid() != cred->uid ||
        geteuid() != cred->uid || setuid(0) == 0 || prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0))
        return -1;
    return 0;
}

int proc_filter_as(const char *const argv[], int in_fd, int out_fd, const proc_cred_t *cred, int timeout_s)
{
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        if (dup2(in_fd, 0) < 0 || dup2(out_fd, 1) < 0) _exit(126);
        int null = open("/dev/null", O_WRONLY);
        if (null >= 0) dup2(null, 2);
        if (drop_to(cred)) _exit(126);
        execv(argv[0], (char *const *)argv);
        _exit(127);
    }
    for (int i = 0; i < timeout_s * 20; i++) {
        int st;
        pid_t r = waitpid(pid, &st, WNOHANG);
        if (r == pid) return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
        if (r < 0 && errno != EINTR) return -1;
        usleep(50000);
    }
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
    return -1;
}

int proc_run_lines_as(const char *cmd, const proc_cred_t *cred, proc_line_cb line, proc_done_cb done, void *user,
                      int *pid_out)
{
    int pid = 0;
    if (proc_run_as(cmd, cred, done, user, &pid) != 0) return -1;
    for (int i = 0; i < MAX_JOBS; i++)
        if (jobs[i].pid == pid) jobs[i].line = line;
    if (pid_out) *pid_out = pid;
    return 0;
}

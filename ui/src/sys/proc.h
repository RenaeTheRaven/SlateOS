/* Commands run in the background, so a slow one never stalls the screen. */
#ifndef CASCADIA_SYS_PROC_H
#define CASCADIA_SYS_PROC_H

#include <stdbool.h>

typedef void (*proc_done_cb)(int status, const char *output, void *user);
typedef void (*proc_line_cb)(const char *line, void *user);

/* sh -c cmd, its stdout and stderr collected (up to 16 KiB); done is called
 * from proc_poll() once it has exited.  0, or -1 if it could not start. */
int proc_run(const char *cmd, proc_done_cb done, void *user);
/* the same, and the child's pid -- also its process group (it calls setsid) */
int proc_run_pid(const char *cmd, proc_done_cb done, void *user, int *pid_out);
/* Reaps what has finished.  Called from the main loop. */
/* Who an app runs as: not root (docs/SECURITY.md).  proc_app_cred() fills
 * it in for the user "slate", from /etc/passwd and /etc/group: its uid and
 * gid, and the groups that open the screen, the touchscreen and the sound
 * (video, input, audio).  false if there is no such user. */
typedef struct {
    unsigned uid, gid;
    int ngroups;
    unsigned groups[8];
    char home[64];
    char data[160];         /* the app's own writable directory: $SLATE_DATA */
} proc_cred_t;
bool proc_app_cred(proc_cred_t *c);
/* the same for AURA's cloud client's own user, "aura" (groups aura, audio) */
bool proc_aura_cred(proc_cred_t *c);
/* proc_run_pid, as cred (setgroups, setgid, setuid, no_new_privs, in a
 * child that ends at once if any of them fails) */
int proc_run_as(const char *cmd, const proc_cred_t *cred, proc_done_cb done, void *user, int *pid_out);
/* argv[0] as cred, stdin from in_fd, stdout to out_fd (both opened by the
 * caller -- root -- so the child needs no access to the files), waited for
 * up to timeout_s.  Its exit status, or -1. */
int proc_filter_as(const char *const argv[], int in_fd, int out_fd, const proc_cred_t *cred, int timeout_s);
/* proc_run_as, with each line of its output handed to line() as it comes
 * (done() then gets what is left over) */
int proc_run_lines_as(const char *cmd, const proc_cred_t *cred, proc_line_cb line, proc_done_cb done, void *user,
                      int *pid_out);
void proc_poll(void);
int proc_running(void);
/* The pipes to watch in poll(), up to max; their count. */
int proc_fds(int *fds, int max);

#endif

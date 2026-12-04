/*
 * The administrator password (docs/SECURITY.md).
 *
 * /etc/slate/admin (root, 0600) holds it salted and hashed, never the
 * password itself:
 *
 *   argon2id m=KIB t=PASSES salt=HEX hash=HEX    what Slate OS checks
 *   shadow=$6$...                                root's /etc/shadow entry
 *                                                (SHA-512 crypt), so the
 *                                                console's login asks for
 *                                                the same password
 *
 * Wrong answers are slowed down: after the third in a row, each waits
 * longer (5 s, 15 s, 30 s, then a minute, up to 5 minutes), counted in
 * /run/slate/admin.fails so that restarting the UI does not reset it.
 */
#ifndef SLATE_SYS_ADMIN_H
#define SLATE_SYS_ADMIN_H

#include <stdbool.h>

#define ADMIN_FILE "/etc/slate/admin"
#define ADMIN_RUN "/run/slate"
#define ADMIN_MIN_LEN 6

bool admin_is_set(void);
/* 0, or -1 with why[] filled in */
int admin_set(const char *password, char *why, int len);
typedef enum { ADMIN_OK, ADMIN_WRONG, ADMIN_WAIT, ADMIN_NONE, ADMIN_ERROR } admin_check_t;
/* checks it (ADMIN_WAIT without checking, while a delay is running: *wait_s
 * says how long is left) */
admin_check_t admin_check(const char *password, int *wait_s);
int admin_wait_left(void);              /* s until the next try is allowed */
int admin_clear(void);                  /* recovery: no administrator */
/* root's shadow entry from the file (a fresh boot's /etc/shadow has none),
 * or locked ("*") when there is no administrator.  0 or -1. */
int admin_apply_shadow(void);

#endif

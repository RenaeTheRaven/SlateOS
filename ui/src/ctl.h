/* The control FIFO (ctl.c). */
#ifndef CASCADIA_CTL_H
#define CASCADIA_CTL_H

int ctl_open(void);
void ctl_close(void);
int ctl_fd(void);
void ctl_poll(void);

#endif

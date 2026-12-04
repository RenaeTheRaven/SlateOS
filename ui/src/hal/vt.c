#include "hal/vt.h"

#include <fcntl.h>
#include <linux/kd.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int vt_fd = -1;

static int open_console(void)
{
    static const char *const paths[] = {"/dev/tty0", "/dev/tty", "/dev/console"};
    for (unsigned i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        int fd = open(paths[i], O_RDWR | O_NOCTTY | O_CLOEXEC);
        if (fd < 0) continue;
        int mode;
        if (ioctl(fd, KDGETMODE, &mode) == 0) return fd;
        close(fd);
    }
    return -1;
}

int vt_take(void)
{
    if (vt_fd < 0) vt_fd = open_console();
    if (vt_fd < 0) return -1;
    return ioctl(vt_fd, KDSETMODE, KD_GRAPHICS) == 0 ? 0 : -1;
}

void vt_give_back(void)
{
    int fd = vt_fd >= 0 ? vt_fd : open_console();
    if (fd < 0) return;
    ioctl(fd, KDSETMODE, KD_TEXT);
    if (fd != vt_fd) close(fd);
}

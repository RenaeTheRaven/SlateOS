/*
 * slate-loop IMAGE DIR FSTYPE [BLOCKSIZE]
 *
 * Mount a read-only image file through a loop device that reads the file
 * with direct I/O.
 *
 * Why: `mount -o loop` reads the image through the page cache of the
 * filesystem it lies on.  With the system image on the tablet's flash
 * (192 MiB of SquashFS in a file on iOS's System partition) that put the
 * whole compressed image into memory beside the pages decompressed from
 * it -- 220 MiB of the tablet's 468, measured on 2026-12-04 -- and what
 * Android actually runs from was evicted and decompressed again without
 * end.  With direct I/O the compressed image is not cached at all: only
 * what was decompressed from it is.
 *
 * The loop device is made with LOOP_CONFIGURE (Linux 5.8), block size
 * BLOCKSIZE (default 4096: direct I/O needs it no smaller than the block
 * size of the device under the file), read-only, autoclear: it goes away
 * with the unmount.  If the kernel will not do direct I/O on this file
 * the mount is made all the same and the fact is said.
 *
 * Exit 0: mounted (stdout says how).  1: not mounted.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <linux/loop.h>

static int configure(int lfd, int ffd, const char *image, unsigned bs, unsigned flags)
{
    struct loop_config cfg;

    memset(&cfg, 0, sizeof cfg);
    cfg.fd = ffd;
    cfg.block_size = bs;
    cfg.info.lo_flags = flags;
    strncpy((char *)cfg.info.lo_file_name, image, LO_NAME_SIZE - 1);
    return ioctl(lfd, LOOP_CONFIGURE, &cfg);
}

int main(int argc, char **argv)
{
    char dev[64], path[96], dio[8] = "?";
    unsigned bs = 4096;
    int ctl, n, lfd, ffd, fd, tries;

    if (argc < 4) {
        fprintf(stderr, "usage: slate-loop IMAGE DIR FSTYPE [BLOCKSIZE]\n");
        return 1;
    }
    if (argc > 4)
        bs = strtoul(argv[4], NULL, 0);
    ffd = open(argv[1], O_RDONLY | O_CLOEXEC);
    if (ffd < 0) { fprintf(stderr, "slate-loop: %s: %s\n", argv[1], strerror(errno)); return 1; }
    ctl = open("/dev/loop-control", O_RDWR | O_CLOEXEC);
    if (ctl < 0) { fprintf(stderr, "slate-loop: /dev/loop-control: %s\n", strerror(errno)); return 1; }

    /* someone else may take the free device between the question and the
     * claim: ask again */
    for (lfd = -1, tries = 0; tries < 8 && lfd < 0; tries++) {
        n = ioctl(ctl, LOOP_CTL_GET_FREE);
        if (n < 0) { fprintf(stderr, "slate-loop: no free loop device: %s\n", strerror(errno)); return 1; }
        snprintf(dev, sizeof dev, "/dev/loop%d", n);
        lfd = open(dev, O_RDONLY | O_CLOEXEC);
        if (lfd < 0) { fprintf(stderr, "slate-loop: %s: %s\n", dev, strerror(errno)); return 1; }
        if (configure(lfd, ffd, argv[1], bs, LO_FLAGS_READ_ONLY | LO_FLAGS_AUTOCLEAR | LO_FLAGS_DIRECT_IO) == 0)
            break;
        if (errno != EBUSY &&
            configure(lfd, ffd, argv[1], 0, LO_FLAGS_READ_ONLY | LO_FLAGS_AUTOCLEAR) == 0)
            break;
        if (errno != EBUSY) { fprintf(stderr, "slate-loop: %s: LOOP_CONFIGURE: %s\n", dev, strerror(errno)); return 1; }
        close(lfd);
        lfd = -1;
    }
    if (lfd < 0) { fprintf(stderr, "slate-loop: every free loop device was taken first\n"); return 1; }

    snprintf(path, sizeof path, "/sys/block/loop%d/loop/dio", n);
    fd = open(path, O_RDONLY);
    if (fd >= 0) {
        if (read(fd, dio, 1) != 1) dio[0] = '?';
        dio[1] = 0;
        close(fd);
    }
    /* lfd stays open across the mount: autoclear acts on the last close */
    if (mount(dev, argv[2], argv[3], MS_RDONLY, NULL) < 0) {
        fprintf(stderr, "slate-loop: mount %s on %s as %s: %s\n", dev, argv[2], argv[3], strerror(errno));
        ioctl(lfd, LOOP_CLR_FD, 0);
        return 1;
    }
    printf("%s on %s, %s\n", argv[1], dev,
           dio[0] == '1' ? "direct I/O (the image itself is not cached)" :
                           "BUFFERED: the kernel would not do direct I/O on this file");
    return 0;
}

// dmrange: make one block device out of listed ranges of another, and nothing
// else of it.  A minimal `dmsetup create` for the emulator's busybox Linux
// (android/storage/README.md, the range test).  Emulator only.
//
//   dmrange NAME TABLE       TABLE: lines "START LENGTH linear DEVICE OFFSET",
//                            all in 512-byte sectors, as dmsetup takes them
//   dmrange -r NAME          remove it
//
// The device appears as /dev/dm-N (devtmpfs); its number is printed.
#include <fcntl.h>
#include <linux/dm-ioctl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#define BUF 65536

static struct dm_ioctl *hdr(char *b, const char *name)
{
	struct dm_ioctl *d = (struct dm_ioctl *)b;

	memset(b, 0, BUF);
	d->version[0] = DM_VERSION_MAJOR;
	d->version[1] = 0;
	d->version[2] = 0;
	d->data_size = BUF;
	d->data_start = sizeof(*d);
	strncpy(d->name, name, sizeof(d->name) - 1);
	return d;
}

static void must(int fd, unsigned long req, struct dm_ioctl *d, const char *what)
{
	if (ioctl(fd, req, d) < 0) {
		perror(what);
		exit(1);
	}
}

int main(int argc, char **argv)
{
	static char b[BUF];
	struct dm_ioctl *d;
	int fd = open("/dev/mapper/control", O_RDWR);

	if (fd < 0)
		fd = open("/dev/device-mapper", O_RDWR);
	if (fd < 0) {
		perror("/dev/mapper/control");
		return 1;
	}
	if (argc == 3 && !strcmp(argv[1], "-r")) {
		d = hdr(b, argv[2]);
		must(fd, DM_DEV_REMOVE, d, "remove");
		return 0;
	}
	if (argc != 3) {
		fprintf(stderr, "dmrange NAME TABLE | dmrange -r NAME\n");
		return 2;
	}
	d = hdr(b, argv[1]);
	must(fd, DM_DEV_CREATE, d, "create");

	d = hdr(b, argv[1]);
	FILE *t = fopen(argv[2], "r");
	if (!t) {
		perror(argv[2]);
		return 1;
	}
	char *p = b + sizeof(*d), line[512];
	unsigned long long start, len, off;
	char type[32], dev[128];
	while (fgets(line, sizeof(line), t)) {
		if (sscanf(line, "%llu %llu %31s %127s %llu", &start, &len, type, dev, &off) != 5)
			continue;
		struct dm_target_spec *s = (struct dm_target_spec *)p;
		char *params = p + sizeof(*s);
		int n = snprintf(params, 256, "%s %llu", dev, off) + 1;
		size_t sz = (sizeof(*s) + n + 7) & ~7UL;

		if (p + sz > b + BUF) {
			fprintf(stderr, "table too long\n");
			return 1;
		}
		s->sector_start = start;
		s->length = len;
		strncpy(s->target_type, type, sizeof(s->target_type) - 1);
		s->next = sz;
		p += sz;
		d->target_count++;
	}
	fclose(t);
	must(fd, DM_TABLE_LOAD, d, "table load");

	unsigned int n = d->target_count;

	d = hdr(b, argv[1]);
	must(fd, DM_DEV_SUSPEND, d, "resume");          // without DM_SUSPEND_FLAG: resume
	printf("dm-%u %u targets\n", minor(d->dev), n);
	return 0;
}

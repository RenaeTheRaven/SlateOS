/* pm ADDR [VALUE]: read or write one 32-bit word of physical memory */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <sys/mman.h>
#include <unistd.h>
int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    unsigned long a = strtoul(argv[1], 0, 0), pg = a & ~0xfffUL;
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) { perror("/dev/mem"); return 1; }
    volatile uint32_t *m = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, pg);
    if (m == MAP_FAILED) { perror("mmap"); return 1; }
    volatile uint32_t *p = m + ((a & 0xfff) >> 2);
    if (argc > 2) *p = strtoul(argv[2], 0, 0);
    if (argc > 3) return 0; /* write only */
    printf("0x%08x\n", *p);
    return 0;
}

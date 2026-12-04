/*
 * slate-image -- a picture, checked and decoded, at the screen's size.
 * Runs as the user slate (never root: the image may come from anywhere),
 * under a memory limit, reading stdin and writing stdout.
 *
 *   slate-image info < img                    "png 4032 3024"
 *   slate-image fill|fit|centre W H < img > out.raw
 *
 * PNG, JPEG and BMP -- and PPM, Slate OS's screenshots -- (stb_image v2.30).  Before anything is decoded: at most
 * 32 MB of file, the format known by its first bytes, and the dimensions
 * read from the header -- at most 8192 a side and 24 megapixels.  The
 * output is W x H XRGB8888 (B, G, R, 0xff), W*H*4 bytes:
 *   fill    scaled to cover the screen, centred, the rest cropped
 *   fit     scaled to fit inside it, black bars
 *   centre  its own size, centred (cropped if larger, black around)
 * Downscaling averages each output pixel's whole area; upscaling is
 * bilinear.
 */
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_PNM
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_MAX_DIMENSIONS 8192
#include "stb_image.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

#define MAX_FILE (32u << 20)
#define MAX_PIXELS (24u * 1000 * 1000)

static const char *kind(const uint8_t *b, size_t n)
{
    if (n >= 8 && !memcmp(b, "\x89PNG\r\n\x1a\n", 8)) return "png";
    if (n >= 3 && b[0] == 0xff && b[1] == 0xd8 && b[2] == 0xff) return "jpeg";
    if (n >= 26 && b[0] == 'B' && b[1] == 'M') return "bmp";
    if (n >= 2 && b[0] == 'P' && b[1] == '6') return "ppm";     /* Slate OS's own screenshots */
    return NULL;
}

static int die(const char *m) { fprintf(stderr, "slate-image: %s\n", m); return 1; }

/* the average of src's area under output pixel (ox, oy) at scale s, or a
 * bilinear sample when enlarging; src is RGB */
static void sample(const uint8_t *src, int sw, int sh, double x0, double y0, double x1, double y1, uint8_t out[3])
{
    if (x1 - x0 <= 1.0 && y1 - y0 <= 1.0) {
        double fx = (x0 + x1) / 2 - 0.5, fy = (y0 + y1) / 2 - 0.5;
        if (fx < 0) fx = 0;
        if (fy < 0) fy = 0;
        int ix = (int)fx, iy = (int)fy;
        int jx = ix + 1 < sw ? ix + 1 : ix, jy = iy + 1 < sh ? iy + 1 : iy;
        double ax = fx - ix, ay = fy - iy;
        for (int c = 0; c < 3; c++) {
            double v = src[(iy * sw + ix) * 3 + c] * (1 - ax) * (1 - ay) + src[(iy * sw + jx) * 3 + c] * ax * (1 - ay) +
                       src[(jy * sw + ix) * 3 + c] * (1 - ax) * ay + src[(jy * sw + jx) * 3 + c] * ax * ay;
            out[c] = (uint8_t)(v + 0.5);
        }
        return;
    }
    int xa = (int)x0, xb = (int)(x1 + 0.999), ya = (int)y0, yb = (int)(y1 + 0.999);
    if (xb > sw) xb = sw;
    if (yb > sh) yb = sh;
    if (xb <= xa) xb = xa + 1;
    if (yb <= ya) yb = ya + 1;
    uint32_t s[3] = {0, 0, 0}, n = 0;
    for (int y = ya; y < yb; y++)
        for (int x = xa; x < xb; x++) {
            const uint8_t *p = src + ((size_t)y * sw + x) * 3;
            s[0] += p[0]; s[1] += p[1]; s[2] += p[2];
            n++;
        }
    for (int c = 0; c < 3; c++) out[c] = (uint8_t)((s[c] + n / 2) / n);
}

int main(int argc, char **argv)
{
    /* a picture made to exhaust memory is stopped here, not by the OOM killer */
    struct rlimit lim = {200u << 20, 200u << 20};
    setrlimit(RLIMIT_AS, &lim);
    if (getuid() == 0 && !getenv("SLATE_IMAGE_AS_ROOT")) return die("not as root (Slate OS runs this as slate)");
    const char *mode = argc > 1 ? argv[1] : "";
    bool info = !strcmp(mode, "info");
    if (!info && (argc != 4 || (strcmp(mode, "fill") && strcmp(mode, "fit") && strcmp(mode, "centre"))))
        return die("usage: slate-image info | fill|fit|centre W H  (stdin -> stdout)");
    int W = info ? 0 : atoi(argv[2]), H = info ? 0 : atoi(argv[3]);
    if (!info && (W < 16 || H < 16 || W > 4096 || H > 4096)) return die("bad size");

    uint8_t *file = malloc(MAX_FILE + 1);
    if (!file) return die("no memory");
    size_t n = 0;
    ssize_t r;
    while (n <= MAX_FILE && (r = read(0, file + n, MAX_FILE + 1 - n)) > 0) n += (size_t)r;
    if (n > MAX_FILE) return die("larger than 32 MB");
    const char *k = kind(file, n);
    if (!k) return die("not a PNG, JPEG, BMP or PPM");
    int sw, sh, ch;
    if (!stbi_info_from_memory(file, (int)n, &sw, &sh, &ch)) return die("damaged or unsupported");
    if (sw <= 0 || sh <= 0 || sw > 8192 || sh > 8192 || (uint64_t)sw * sh > MAX_PIXELS) return die("too many pixels (24 megapixels at most)");
    if (info) { printf("%s %d %d\n", k, sw, sh); return 0; }

    uint8_t *src = stbi_load_from_memory(file, (int)n, &sw, &sh, &ch, 4);
    free(file);
    if (!src) return die(stbi_failure_reason());
    /* transparency over black (a transparent pixel's colour is anything),
     * packed down to RGB in place */
    for (size_t i = 0, np = (size_t)sw * sh; i < np; i++) {
        unsigned a = src[i * 4 + 3];
        for (int c = 0; c < 3; c++) src[i * 3 + c] = (uint8_t)((src[i * 4 + c] * a + 127) / 255);
    }

    /* the scale, and where the picture lands on the screen */
    double s;
    if (!strcmp(mode, "fill")) s = (double)W / sw > (double)H / sh ? (double)W / sw : (double)H / sh;
    else if (!strcmp(mode, "fit")) s = (double)W / sw < (double)H / sh ? (double)W / sw : (double)H / sh;
    else s = 1.0;
    double dw = sw * s, dh = sh * s, ox = (W - dw) / 2, oy = (H - dh) / 2;

    uint8_t *row = malloc((size_t)W * 4);
    if (!row) return die("no memory");
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            uint8_t *q = row + (size_t)x * 4, px[3] = {0, 0, 0};
            double sx0 = (x - ox) / s, sx1 = (x + 1 - ox) / s, sy0 = (y - oy) / s, sy1 = (y + 1 - oy) / s;
            if (sx0 >= 0 && sy0 >= 0 && sx1 <= sw + 1e-9 && sy1 <= sh + 1e-9) sample(src, sw, sh, sx0, sy0, sx1, sy1, px);
            q[0] = px[2]; q[1] = px[1]; q[2] = px[0]; q[3] = 0xff;
        }
        if (fwrite(row, 4, W, stdout) != (size_t)W) return die("could not write");
    }
    return fflush(stdout) == 0 ? 0 : die("could not write");
}

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "puff.h"

/* Только doom19s.zip от 03.02.1995. Сборщик сверяет SHA-256 архива */
static int inflate(unsigned char *dst, unsigned long size, unsigned char *src, unsigned long count) {
    unsigned long written = size;
    return puff(dst, &written, src, &count) == 0 && written == size;
}

int unpack_shareware(void) {
    if (!access("doom1.wad", R_OK)) return 1;
    enum { first = 1439232, second = 994588, packed = 993850, wad = 4196020 };
    int fd = open("doom19s.zip", O_RDONLY);
    if (fd < 0) return 0;
    unsigned char *parts = malloc(first + second);
    unsigned char *data = malloc(wad);
    /* Первая часть записана без сжатия. Во вторую попадает конец WAD */
    int ok = parts && data &&
        lseek(fd, 17262, SEEK_SET) == 17262 && read(fd, parts, first) == first &&
        lseek(fd, 1456534, SEEK_SET) == 1456534 && read(fd, data, packed) == packed &&
        inflate(parts + first, second, data, packed) &&
        inflate(data, wad, parts + 175831, 1734079);
    close(fd);
    if (ok) {
        fd = open("doom1.tmp", O_WRONLY | O_CREAT | O_EXCL, 0644);
        ok = fd >= 0;
        if (ok) {
            int n = write(fd, data, wad);
            ok = !close(fd) && n == wad && !rename("doom1.tmp", "doom1.wad");
            if (!ok) unlink("doom1.tmp");
        }
    }
    free(data);
    free(parts);
    return ok;
}

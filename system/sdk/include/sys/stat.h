#ifndef D2_SYS_STAT_H
#define D2_SYS_STAT_H

#include <sys/types.h>

struct stat {
    off_t st_size;
    mode_t st_mode;
};

int fstat(int fd, struct stat *info);
int stat(const char *path, struct stat *info);
int mkdir(const char *path, mode_t mode);

#endif

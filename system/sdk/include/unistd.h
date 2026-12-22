#ifndef D2_UNISTD_H
#define D2_UNISTD_H

#include <sys/types.h>

#define F_OK 0
#define X_OK 1
#define W_OK 2
#define R_OK 4
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2

int access(const char *path, int mode);
int close(int fd);
ssize_t read(int fd, void *dst, size_t size);
ssize_t write(int fd, const void *src, size_t size);
off_t lseek(int fd, off_t offset, int origin);
int unlink(const char *path);

#endif

#ifndef D2_D2FS_H
#define D2_D2FS_H

#include <stddef.h>

/* Файл только для чтения. Буфер остаётся у вызывающего до успешного снятия */
int d2_mount(const char *path, const void *data, size_t size);
/* Ресурс с хоста. Имя действует только в госте, чтение происходит по частям */
int d2_mount_resource(const char *path, unsigned id);
int d2_unmount(const char *path);

#endif

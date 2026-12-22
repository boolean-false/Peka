#ifndef PEKA_DEVICES_H
#define PEKA_DEVICES_H

#include "d2.h"

enum {
    D2_DEV_CPU = 1, D2_DEV_RAM, D2_DEV_VIDEO, D2_DEV_AUDIO, D2_DEV_HDD,
    D2_DEV_FDD, D2_DEV_CLOCK, D2_DEV_KEYBOARD, D2_DEV_SERIAL, D2_DEV_RESOURCES, D2_DEV_MOUSE,
    D2_DEV_NET = 12, /* Потоки, дейтаграммы, внешний шлюз. value - максимум байтов в дейтаграмме */
    D2_DEV_SHARED = 13, /* Shared USB. value - номер папки в мире */
    D2_DEV_USB = 14, /* value - разъём 1 или 2, caps - версия протокола или 0 */
    D2_DISK_READ = 1, D2_DISK_WRITE = 2, D2_DISK_FLUSH = 3,
    D2_DISK_READABLE = 1, D2_DISK_WRITABLE = 2, D2_DISK_REMOVABLE = 4,
    D2_SECTOR_SIZE = 512, D2_MAX_SECTORS = 32,
    D2_UNAVAILABLE = -1, D2_INVALID = -2, D2_NO_MEDIA = -3, D2_STALE = -4,
    D2_READ_ONLY = -5, D2_IO_ERROR = -6, D2_NO_SPACE = -7,
    D2_BAD_CHECKSUM = -8, D2_BAD_IMAGE = -9, D2_NO_MEMORY = -10,
    D2_WORLD_MEMORY = -14, D2_WORLD_STORAGE = -15
};

typedef struct {
    d2_u32 size, version, index, handle, kind, caps, value, generation;
} d2_device;

typedef struct {
    d2_u32 size, version, handle, op, generation, sector, count, buffer;
} d2_disk_request;

enum { D2_CAP_CRYPTO=1, D2_CAP_FONT=2 };
typedef struct {
    d2_u32 size, version, handle, machine, d2ir, kind, caps, value;
    char model[32];
} d2_info;

static inline int d2_machine_version(void) { return d2_sys(D2_MACHINE_INFO,-1); }
static inline int d2_machine_caps(void) { return d2_sys(D2_MACHINE_INFO,-2); }

static inline int d2_describe(unsigned handle,d2_info *info) {
    info->size=sizeof(*info);
    info->version=1;
    info->handle=handle;
    return d2_sys(D2_MACHINE_INFO,(int)(__UINTPTR_TYPE__)info);
}

/* Дескриптор в новой таблице устройств. После смены дискеты возвращает D2_STALE */
static inline int d2_boot_device(void) {
    return d2_sys(D2_BOOT_DEVICE, 0);
}

static inline int d2_device_at(d2_u32 index, d2_device *d) {
    d->size = sizeof(*d);
    d->version = 1;
    d->index = index;
    return d2_sys(D2_DEVICE_ENUM, (int)(__UINTPTR_TYPE__)d);
}

static inline int d2_disk_transfer(const d2_device *d, d2_u32 op, d2_u32 sector,
                                   d2_u32 count, const void *buf) {
    d2_disk_request r = {sizeof(r), 1, d->handle, op, d->generation, sector, count,
                         (d2_u32)(__UINTPTR_TYPE__)buf};
    return d2_sys(D2_DEVICE_REQUEST, (int)(__UINTPTR_TYPE__)&r);
}

static inline int d2_disk_read(const d2_device *d, d2_u32 sector, d2_u32 count, void *buf) {
    return d2_disk_transfer(d, D2_DISK_READ, sector, count, buf);
}

static inline int d2_disk_write(const d2_device *d, d2_u32 sector, d2_u32 count, const void *buf) {
    return d2_disk_transfer(d, D2_DISK_WRITE, sector, count, buf);
}

static inline int d2_disk_flush(const d2_device *d) {
    return d2_disk_transfer(d, D2_DISK_FLUSH, 0, 0, 0);
}

#endif

#ifndef PEKA_BOOT_H
#define PEKA_BOOT_H

#include "d2_devices.h"

enum {
    D2_BOOT_MAGIC=0x31423244, D2_BOOT_VERSION=1, D2_BOOT_MAX=4*1024*1024,
    D2_BAD_RECORD=-11, D2_EMPTY_RECORD=-12
};

typedef struct {
    d2_u32 magic, version, first, bytes, checksum, reserved[123];
} d2_boot_record;

/* Длина программы в байтах, смещение от начала носителя в секторах */
static inline int d2_read_boot_record(const d2_device *d, d2_boot_record *record) {
    if (!d->value) return D2_NO_MEDIA;
    int n=d2_disk_read(d,0,1,record);
    if (n!=1) return n<0?n:D2_IO_ERROR;
    for (int i=0;i<123;i++) if (record->reserved[i]) return D2_BAD_RECORD;
    if (!(record->magic|record->version|record->first|record->bytes|record->checksum))
        return D2_EMPTY_RECORD;
    if (record->magic!=D2_BOOT_MAGIC || record->version!=D2_BOOT_VERSION ||
        !record->first || record->first>=d->value || record->bytes<17 ||
        record->bytes>D2_BOOT_MAX || (record->bytes+511)/512>d->value-record->first)
        return D2_BAD_RECORD;
    return 0;
}

#endif

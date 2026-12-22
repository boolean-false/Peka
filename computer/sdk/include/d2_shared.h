#ifndef PEKA_SHARED_H
#define PEKA_SHARED_H

#include <d2_devices.h>

enum {
    D2_SHARE_SCAN=1, D2_SHARE_LIST, D2_SHARE_READ, D2_SHARE_WRITE,
    D2_SHARE_REPLACE, D2_SHARE_COMMIT, D2_SHARE_CANCEL,
    D2_SHARE_FILE=1, D2_SHARE_DIR=2,
    D2_SHARE_ENTRIES=2048, D2_SHARE_BYTES=64*1024*1024, D2_SHARE_BLOCK=65536
};

/* Передаём имя одного компонента. Корневой каталог имеет номер 0 */
typedef struct {
    d2_u32 id, parent, type, bytes, revision;
    char name[48];
} d2_shared_entry;

typedef struct {
    d2_u32 size, version, handle, generation, op, revision, id, offset, length, buffer;
} d2_shared_request;

_Static_assert(sizeof(d2_shared_entry)==68,"d2_shared_entry");
_Static_assert(sizeof(d2_shared_request)==40,"d2_shared_request");

static inline int d2_shared(const d2_device *device, unsigned op, unsigned revision,
                            unsigned id, unsigned offset, const void *buf, unsigned length) {
    d2_shared_request r={sizeof(r),1,device->handle,device->generation,op,revision,id,
                         offset,length,(d2_u32)(__UINTPTR_TYPE__)buf};
    return d2_sys(D2_SHARED,(int)(__UINTPTR_TYPE__)&r);
}

#endif

#ifndef PEKOS_FS_H
#define PEKOS_FS_H

#include <d2_boot.h>

/* Номер 0 обозначает корень. Страницы каталога добавляются по мере заполнения */
enum {
    FS_FILE=1, FS_DIR=2, FS_SYSTEM=4, FS_TOOL=8, FS_MANAGED=16, FS_PRIVATE=32,
    FS_NAMES=48, FS_PAGE=128, FS_PAGES=8, FS_SLOTS=FS_PAGE*FS_PAGES, FS_RUNS=8, FS_FIRST=96,
    FS_CHUNK=16384, FS_LIMIT=262144,
    FS_MISSING=-2, FS_IO=-5, FS_RO=-13, FS_BUSY=-16, FS_EXISTS=-17,
    FS_NOT_DIR=-20, FS_IS_DIR=-21, FS_INVALID=-22, FS_FULL=-28,
    FS_LONG=-36, FS_NOT_EMPTY=-39, FS_CHANGED=-116, FS_CATALOG=-23,
    FS_WORLD_MEMORY=-122, FS_WORLD_STORAGE=-123, FS_RAM=-124, FS_KERNEL_MEMORY=-125,
    FS_ENV_FULL=-126, FS_APP_LIMIT=-127, FS_WIFI_LIMIT=-128
};

typedef struct { unsigned start, count; } FsRun;
typedef struct {
    unsigned short type, flags;
    unsigned parent, size, revision;
    char name[FS_NAMES];
    FsRun runs[FS_RUNS];
} FsEntry;

typedef struct {
    unsigned magic, version, sectors, revision, sum;
    unsigned extra, side, checks[FS_PAGES-1], boot_start, boot_bytes, boot_sum;
    unsigned reserved[23-FS_PAGES];
} FsHeader;

typedef struct {
    FsHeader header;
    FsEntry entries[FS_SLOTS-1];
} FsIndex;

typedef struct Volume {
    d2_device disk;
    int online;
    struct Volume *backing;
    struct PackedCache *packed;
    int file;
    FsIndex table;
    const FsIndex *previous;
    unsigned short sharedId[FS_SLOTS];
    unsigned char buf[FS_CHUNK];
} Volume;

static inline int fs_slots(const Volume *v) {
    return (v->table.header.extra+1)*FS_PAGE;
}

static inline FsEntry *fs_entry(Volume *v, int id) {
    return id>0 && id<FS_SLOTS ? &v->table.entries[id-1] : 0;
}

/* Хостовые утилиты подключают транспорт образа вместо шины */
int fs_io(Volume *v, int op, unsigned sector, unsigned count, void *data);
unsigned fs_capacity(FsIndex *index);
int fs_mount(Volume *v, const d2_device *device);
int fs_image(Volume *v,Volume *source,int file,unsigned sectors);
int fs_format(Volume *v, const d2_device *device);
int fs_find(Volume *v, int cwd, const char *path);
int fs_path(Volume *v, int id, char *out, unsigned cap);
int fs_valid_name(const char *name);
int fs_create(Volume *v, int cwd, const char *path, int type);
int fs_remove(Volume *v, int id);
int fs_publish_file(Volume *v, int from, int to);
int fs_rename(Volume *v, int id, int cwd, const char *path);
int fs_read(Volume *v, int id, unsigned pos, void *buf, unsigned bytes);
int fs_read_private(Volume *v,int id,void *data,unsigned bytes);
int fs_write(Volume *v, int id, unsigned pos, const void *buf, unsigned bytes);
int fs_replace(Volume *v, int cwd, const char *path, const void *buf, unsigned bytes);
int fs_copy(Volume *src, int id, Volume *dst, int cwd, const char *path);
void fs_begin(Volume *draft,const Volume *live);
int fs_commit(Volume *live,Volume *draft,int kernel);
int fs_protect(Volume *v,int id,unsigned extra);
int fs_record(Volume *v,int id,d2_boot_record *record);
int fs_boot(Volume *v, int id);
unsigned fs_free(Volume *v);
unsigned fs_free_entries(Volume *v);

int share_sync(Volume *v,const d2_device *device,int force);
int share_read(Volume *v,int id,unsigned pos,void *buf,unsigned bytes);
int share_stage(Volume *v,int id,Volume *src,int from,unsigned pos,const unsigned char *data,unsigned bytes);
int share_publish(Volume *v,int id,const FsEntry *next);
int share_replace(Volume *v,int from,int to);
void share_cancel(Volume *v);

#endif

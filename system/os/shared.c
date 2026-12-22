/* Shared USB. В PekOS остаётся только каталог, данные читаем по запросу */
#include "system.h"
#include <d2_shared.h>

_Static_assert(D2_SHARE_ENTRIES<=65535,"Shared USB");

/* В каждый момент ядро ведёт одну пакетную копию. Пока она не опубликована,
   в обмен нельзя подмешивать запись другого процесса */
static Volume *writer;

static int busy(Volume *v) {
    return writer && writer!=v;
}

/* Номера разъёма и места в каталоге PekOS живут независимо.
   При повторном чтении оставляем открытые файлы в прежних слотах */
static int index_rows(Volume *v,d2_shared_entry *rows,unsigned count) {
    unsigned short slots[D2_SHARE_ENTRIES+1];
    memset(slots,0,sizeof(slots));
    for (unsigned i=0;i<count;i++) slots[rows[i].id]=FS_SLOTS;
    for (int id=1;id<FS_SLOTS;id++) {
        unsigned key=v->sharedId[id];
        if (slots[key]) slots[key]=id;
        else v->sharedId[id]=0;
    }
    memset(&v->table,0,sizeof(v->table));
    unsigned next=1;
    for (unsigned i=0;i<count;i++) {
        d2_shared_entry *r=rows+i;
        unsigned id=slots[r->id];
        if (id==FS_SLOTS) {
            while (next<FS_SLOTS && v->sharedId[next]) next++;
            if (next==FS_SLOTS) return FS_CATALOG;
            v->sharedId[next]=r->id;
            id=slots[r->id]=next++;
        }
        FsEntry *e=fs_entry(v,id);
        e->type=r->type==D2_SHARE_DIR?FS_DIR:FS_FILE;
        e->size=r->bytes;
        e->revision=r->revision;
        strcpy(e->name,r->name);
        if (id/FS_PAGE>v->table.header.extra) v->table.header.extra=id/FS_PAGE;
    }
    for (unsigned i=0;i<count;i++) {
        d2_shared_entry *r=rows+i;
        unsigned parent=slots[r->parent];
        if (r->parent && (!parent || fs_entry(v,parent)->type!=FS_DIR)) return FS_IO;
        fs_entry(v,slots[r->id])->parent=parent;
    }
    return 0;
}

static int read_rows(Volume *v,const d2_device *device,int rev,d2_shared_entry *rows) {
    unsigned cursor=0,count=0;
    for (;;) {
        unsigned cap=sizeof(v->buf)/sizeof(*rows);
        if (cap>FS_SLOTS-count) cap=FS_SLOTS-count;
        int n=d2_shared(device,D2_SHARE_LIST,rev,cursor,0,rows+count,cap*sizeof(*rows));
        if (n<0) return n;
        if ((unsigned)n>cap) return FS_IO;
        if (count+n>=FS_SLOTS) return FS_CATALOG;
        for (int i=0;i<n;i++) {
            const d2_shared_entry *r=rows+count++;
            if (r->id<=cursor || r->id>D2_SHARE_ENTRIES || r->parent>D2_SHARE_ENTRIES ||
                (r->type!=D2_SHARE_FILE && r->type!=D2_SHARE_DIR) || r->bytes>D2_SHARE_BYTES ||
                !memchr(r->name,0,sizeof(r->name)) || strlen(r->name)>=FS_NAMES ||
                !fs_valid_name(r->name)) return FS_IO;
            cursor=r->id;
        }
        if ((unsigned)n<cap) return index_rows(v,rows,count);
    }
}

int share_sync(Volume *v,const d2_device *device,int force) {
    int rev=d2_shared(device,D2_SHARE_SCAN,0,force,0,NULL,0);
    if (rev<0) return rev;
    if (v->disk.generation!=device->generation) memset(v->sharedId,0,sizeof(v->sharedId));
    else if (v->online && v->table.header.revision==(unsigned)rev) return 0;
    v->online=0;
    d2_shared_entry *rows=malloc(FS_SLOTS*sizeof(*rows));
    if (!rows) return FS_KERNEL_MEMORY;
    int err=read_rows(v,device,rev,rows);
    free(rows);
    if (err) return err;
    v->backing=NULL;
    v->previous=NULL;
    v->disk=*device;
    v->disk.value=D2_SHARE_BYTES/512;
    v->table.header.sectors=v->disk.value;
    v->table.header.revision=rev;
    v->online=1;
    return 0;
}

static unsigned key_for(Volume *v,int id) {
    if (!id || v->sharedId[id]) return v->sharedId[id];
    unsigned char used[D2_SHARE_ENTRIES+1];
    memset(used,0,sizeof(used));
    for (int i=1;i<FS_SLOTS;i++) used[v->sharedId[i]]=1;
    for (unsigned key=1;key<=D2_SHARE_ENTRIES;key++)
        if (!used[key]) return v->sharedId[id]=key;
    return 0;
}

int share_read(Volume *v,int id,unsigned pos,void *buf,unsigned bytes) {
    unsigned done=0;
    while (done<bytes) {
        unsigned n=bytes-done;
        if (n>D2_SHARE_BLOCK) n=D2_SHARE_BLOCK;
        int got=d2_shared(&v->disk,D2_SHARE_READ,v->table.header.revision,v->sharedId[id],pos+done,
                          (unsigned char *)buf+done,n);
        if (got!=(int)n) return got<0?got:FS_IO;
        done+=n;
    }
    return done;
}

void share_cancel(Volume *v) {
    if (writer!=v) return;
    d2_shared(&v->disk,D2_SHARE_CANCEL,0,0,0,NULL,0);
    writer=NULL;
}

int share_stage(Volume *v,int id,Volume *src,int from,unsigned pos,const unsigned char *data,unsigned bytes) {
    if (busy(v)) return FS_BUSY;
    unsigned key=key_for(v,id);
    if (!key) return FS_CATALOG;
    writer=v;
    int copy=src && !data;
    if (copy) bytes=fs_entry(src,from)->size;
    int op=src==v && from==id?D2_SHARE_WRITE:D2_SHARE_REPLACE;
    unsigned done=0;
    do {
        unsigned n=bytes-done;
        if (n>FS_CHUNK) n=FS_CHUNK;
        const void *buf=data?data+done:v->buf;
        if (copy && n) {
            int got=fs_read(src,from,done,v->buf,n);
            if (got!=(int)n) return got<0?got:FS_IO;
        }
        int rc=d2_shared(&v->disk,op,v->table.header.revision,key,pos+done,buf,n);
        if (rc) return rc;
        done+=n;
        op=D2_SHARE_WRITE;
    } while (done<bytes);
    return 0;
}

static int describe(Volume *v,d2_shared_entry *out,int id,const FsEntry *e) {
    if (strlen(e->name)>=sizeof(out->name)) return FS_LONG;
    memset(out,0,sizeof(*out));
    out->id=key_for(v,id);
    out->parent=key_for(v,e->parent);
    if (!out->id || (e->parent && !out->parent)) return FS_CATALOG;
    out->type=e->type==FS_FILE?D2_SHARE_FILE:e->type==FS_DIR?D2_SHARE_DIR:0;
    out->bytes=e->size;
    out->revision=e->revision;
    strcpy(out->name,e->name);
    return 0;
}

int share_publish(Volume *v,int id,const FsEntry *next) {
    if (busy(v)) return FS_BUSY;
    d2_shared_entry one,*rows=&one;
    unsigned n=0,revision=v->table.header.revision;
    int rc=0;
    if (next) {
        rc=describe(v,&one,id,next);
        n=1;
    } else {
        unsigned count=fs_slots(v)-1;
        rows=malloc(count*sizeof(*rows));
        if (!rows) return FS_KERNEL_MEMORY;
        for (unsigned i=1;!rc && i<=count;i++) {
            const FsEntry *old=&v->previous->entries[i-1];
            FsEntry *e=fs_entry(v,i);
            if (old->type!=e->type || old->revision!=e->revision)
                rc=describe(v,rows+n++,i,e);
        }
    }
    if (!rc) rc=d2_shared(&v->disk,D2_SHARE_COMMIT,revision,0,0,rows,n*sizeof(*rows));
    if (!next) free(rows);
    if (!rc) {
        if (next) {
            if (!next->type) v->sharedId[id]=0;
        } else {
            for (int i=1;i<fs_slots(v);i++) if (!fs_entry(v,i)->type) v->sharedId[i]=0;
        }
        v->table.header.revision++;
        if (writer==v) writer=NULL;
    } else share_cancel(v);
    return rc;
}

int share_replace(Volume *v,int from,int to) {
    Volume *draft=malloc(sizeof(*draft));
    if (!draft) return FS_KERNEL_MEMORY;
    fs_begin(draft,v);
    FsEntry *dst=fs_entry(v,to);
    int rc=fs_copy(v,from,draft,dst->parent,dst->name);
    if (rc>0) rc=fs_remove(draft,from);
    if (!rc) rc=fs_commit(v,draft,0);
    share_cancel(draft);
    free(draft);
    return rc;
}

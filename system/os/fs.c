/* D2FS. Указатели на дополнительные страницы меняются вместе с корнем */
#include "fs.h"
#include <string.h>

enum { MAGIC=0x53463244, VERSION=3, BANK=32, SECTOR=512 };

_Static_assert(sizeof(FsIndex)==FS_PAGES*FS_CHUNK && sizeof(FsEntry)==128, "D2FS");
_Static_assert(sizeof(d2_boot_record)==SECTOR, "D2B1");

#if !defined(D2_NATIVE) && !defined(D2_DISK_IMAGE)
#include "packed.h"
#include <stdlib.h>

typedef struct PackedCache {
    PackedIndex index;
    unsigned current;
    unsigned char input[PK_BLOCK],data[PK_BLOCK];
} PackedCache;

static int packed_read(Volume *v,unsigned pos,unsigned bytes,unsigned char *dst) {
    PackedCache *cache=v->packed;
    PackedIndex *idx=&cache->index;
    if (pos>idx->bytes || bytes>idx->bytes-pos) return FS_IO;
    while (bytes) {
        unsigned i=pos/PK_BLOCK;
        if (cache->current!=i+1) {
            unsigned start=packed_start(idx,i),len=idx->entry[i].end-start;
            unsigned n=idx->bytes-i*PK_BLOCK;
            if (n>PK_BLOCK) n=PK_BLOCK;
            cache->current=0;
            int got=fs_read(v->backing,v->file,start,cache->input,len);
            if (got<0) return got;
            if ((unsigned)got!=len || !packed_decode(cache->data,n,cache->input,len,idx->entry[i].check)) return FS_IO;
            cache->current=i+1;
        }
        unsigned offset=pos%PK_BLOCK,n=PK_BLOCK-offset;
        if (n>bytes) n=bytes;
        memcpy(dst,cache->data+offset,n);
        dst+=n;
        pos+=n;
        bytes-=n;
    }
    return 0;
}

int fs_io(Volume *v, int op, unsigned sector, unsigned count, void *data) {
    if (v->backing) {
        if (op!=D2_DISK_READ) return FS_RO;
        if (sector>v->disk.value || count>v->disk.value-sector) return FS_IO;
        if (v->packed) return packed_read(v,sector*SECTOR,count*SECTOR,data);
        int n=fs_read(v->backing,v->file,sector*SECTOR,data,count*SECTOR);
        return n<0?n:n==(int)(count*SECTOR)?0:FS_IO;
    }
    int n=d2_disk_transfer(&v->disk,op,sector,count,data);
    if (n==(int)count) return 0;
    if (n==D2_STALE || n==D2_NO_MEDIA) {
        v->online=0;
        return FS_CHANGED;
    }
    if (n==D2_READ_ONLY) return FS_RO;
    if (n==D2_WORLD_STORAGE) return FS_WORLD_STORAGE;
    return n==D2_NO_SPACE?FS_FULL:FS_IO;
}
#endif

static unsigned sum(unsigned value, const void *data, unsigned size) {
    const unsigned char *p=data;
    unsigned a=value&65535, b=value>>16;
    while (size) {
        unsigned n=size>5552?5552:size;
        size-=n;
        while (n--) { a+=*p++; b+=a; }
        a%=65521;
        b%=65521;
    }
    return a+(b<<16);
}

static unsigned sectors(unsigned bytes) { return (bytes+511)/SECTOR; }
static int slash(int ch) { return ch=='/' || ch=='\\'; }
static int same(const char *a, const char *b) {
    for (;*a && *b;a++,b++) {
        unsigned char x=*a,y=*b;
        if (x>='a' && x<='z') x-=32;
        if (y>='a' && y<='z') y-=32;
        if (x!=y) return 0;
    }
    return *a==*b;
}

int fs_valid_name(const char *name) {
    if (!name[0] || same(name,".") || same(name,"..")) return 0;
    for (;*name;name++) {
        if ((unsigned char)*name<32 || slash(*name) || strchr(":*?\"<>|",*name)) return 0;
    }
    return 1;
}

static int valid_parent(Volume *v, int dir, int child) {
    for (int n=0;dir && n<FS_SLOTS;n++) {
        FsEntry *e=fs_entry(v,dir);
        if (!e || dir>=fs_slots(v) || e->type!=FS_DIR || dir==child) return 0;
        dir=e->parent;
    }
    return dir==0;
}

unsigned fs_capacity(FsIndex *index) {
    FsHeader *h=&index->header;
    if (h->magic!=MAGIC || h->version!=VERSION ||
        h->extra>=FS_PAGES || h->side>=(1u<<h->extra) ||
        h->sectors<=FS_FIRST+2*BANK*h->extra || h->sectors>FS_LIMIT)
        return 0;
    for (unsigned i=h->extra;i<FS_PAGES-1;i++) if (h->checks[i]) return 0;
    if (!h->boot_start && (h->boot_bytes || h->boot_sum)) return 0;
    unsigned check=h->sum;
    h->sum=0;
    unsigned actual=sum(1,index,FS_CHUNK);
    h->sum=check;
    return check==actual?h->sectors:0;
}

/* Проверяем не только сумму, но и все пути и физические границы до первой записи */
static unsigned data_end(const FsHeader *h) { return h->sectors-2*BANK*h->extra; }

static unsigned page_sector(FsHeader *h,unsigned i) {
    return h->sectors-(2*(i+1)-((h->side>>i)&1))*BANK;
}

/* Проверка пересечений за один проход. На самый большой HDD нужно 32 КиБ */
static int mark(unsigned *map,unsigned first,unsigned count) {
    while (count) {
        unsigned off=first%32,n=32-off;
        if (n>count) n=count;
        unsigned mask=(~0u>>(32-n))<<off;
        if (map[first/32]&mask) return 0;
        map[first/32]|=mask;
        first+=n;
        count-=n;
    }
    return 1;
}

static int read_pages(Volume *v, int bank) {
    FsHeader *h=&v->table.header;
    unsigned capacity=fs_capacity(&v->table);
    if (!capacity || (capacity!=v->disk.value && !(v->backing && v->disk.value==FS_LIMIT)) || (h->revision&1)!=(unsigned)bank) return 0;
    for (unsigned i=0;i<sizeof(h->reserved)/sizeof(unsigned);i++) if (h->reserved[i]) return 0;
    if (h->boot_start) {
        d2_boot_record r;
        if (fs_io(v,D2_DISK_READ,0,1,&r) || r.magic!=D2_BOOT_MAGIC || r.version!=1 ||
            r.first!=h->boot_start || r.bytes!=h->boot_bytes || r.checksum!=h->boot_sum) return 0;
    }
    for (unsigned i=0;i<h->extra;i++) {
        unsigned char *p=(unsigned char *)&v->table+(i+1)*FS_CHUNK;
        if (fs_io(v,D2_DISK_READ,page_sector(h,i),BANK,p) || sum(1,p,FS_CHUNK)!=h->checks[i]) return 0;
    }
    return 1;
}

static int valid(Volume *v, int bank) {
    if (!read_pages(v,bank)) return 0;
    FsHeader *h=&v->table.header;
    unsigned used[FS_LIMIT/32];
    unsigned short names[FS_SLOTS*2];
    /* В гостевом CC инициализатор массива порождает запись для каждого элемента */
    memset(used,0,((h->sectors+31)/32)*sizeof(*used));
    memset(names,0,sizeof(names));
    for (int i=1;i<fs_slots(v);i++) {
        FsEntry *e=fs_entry(v,i);
        if (!e->type) continue;
        if (!e->revision || e->revision>h->revision ||
            (e->type!=FS_DIR && e->type!=FS_FILE) || e->flags&~(FS_SYSTEM|FS_TOOL|FS_MANAGED|FS_PRIVATE) ||
            ((e->flags&FS_PRIVATE) && e->flags!=(FS_SYSTEM|FS_PRIVATE)) ||
            ((e->flags&FS_TOOL) && !(e->flags&FS_SYSTEM)) ||
            (e->type==FS_DIR && (e->size || e->flags)) ||
            e->size>data_end(h)*SECTOR || !memchr(e->name,0,FS_NAMES) ||
            !fs_valid_name(e->name) || !valid_parent(v,e->parent,i)) return 0;
        unsigned key=e->parent;
        for (const char *s=e->name;*s;s++) key=key*33+((unsigned char)*s|32);
        key%=FS_SLOTS*2;
        while (names[key]) {
            FsEntry *other=fs_entry(v,names[key]);
            if (other->parent==e->parent && same(e->name,other->name)) return 0;
            key=(key+1)%(FS_SLOTS*2);
        }
        names[key]=i;
        unsigned left=sectors(e->size);
        for (int j=0;j<FS_RUNS;j++) {
            FsRun *r=&e->runs[j];
            if (!left) {
                if (r->start || r->count) return 0;
                continue;
            }
            if (!r->count || r->count>left || r->start<FS_FIRST ||
                r->start>data_end(h)-r->count) return 0;
            if (!mark(used,r->start,r->count)) return 0;
            left-=r->count;
        }
        if (left) return 0;
    }
    return 1;
}

static int setup(Volume *v, const d2_device *device) {
    v->online=0;
    v->backing=NULL;
    v->packed=NULL;
    if (device->value<=FS_FIRST || device->value>FS_LIMIT) return FS_INVALID;
    v->previous=NULL;
    v->disk=*device;
    return 0;
}

static int mount_index(Volume *v) {
    int err;
    // Сначала проверяем более свежий корень. Любой его сбой оставляет вторую копию
    unsigned char roots[2][FS_CHUNK];
    unsigned revision[2]={0};
    int failure=FS_INVALID;
    for (int i=0;i<2;i++) {
        err=fs_io(v,D2_DISK_READ,(1+i)*BANK,BANK,roots[i]);
        if (err==FS_IO) { memset(roots[i],0,FS_CHUNK); failure=err; continue; }
        if (err) return err;
        memcpy(&revision[i],roots[i]+12,sizeof(unsigned));
    }
    for (int n=0;n<2;n++) {
        int bank=(revision[1]>revision[0])^n;
        memcpy(&v->table,roots[bank],FS_CHUNK);
        if (!valid(v,bank)) continue;
        unsigned active=(v->table.header.extra+1)*FS_CHUNK;
        memset((unsigned char *)&v->table+active,0,sizeof(v->table)-active);
        v->online=1;
        return 0;
    }
    return failure;
}

int fs_mount(Volume *v, const d2_device *device) {
    int err=setup(v,device);
    return err?err:mount_index(v);
}

#if !defined(D2_NATIVE) && !defined(D2_DISK_IMAGE)
static int fits(const FsIndex *table,unsigned end);
/* Перед записью на дискету проверяем файл тем же кодом, что реальный том */
int fs_image(Volume *v,Volume *source,int file,unsigned sectors) {
    d2_device disk={.value=sectors,.caps=D2_DISK_READABLE};
    int err=setup(v,&disk);
    if (err) return err;
    FsEntry *e=fs_entry(source,file);
    if (!e || e->type!=FS_FILE || e->size%SECTOR || e->size>sectors*SECTOR) return FS_INVALID;
    v->backing=source;
    v->file=file;
    unsigned stored=e->size;
    if (sectors==FS_LIMIT) {
        unsigned head[2];
        if (fs_read(source,file,0,head,8)!=8) return FS_INVALID;
        if (head[0]==PK_MAGIC) {
            if (head[1]>PK_MAX) return FS_INVALID;
            PackedCache *cache=malloc(sizeof(*cache));
            if (!cache) return FS_KERNEL_MEMORY;
            v->packed=cache;
            cache->current=0;
            unsigned header=8+8*packed_count(head[1]);
            if (fs_read(source,file,0,&cache->index,header)!=(int)header ||
                cache->index.bytes!=head[1] || !packed_valid(&cache->index,stored)) return FS_INVALID;
            stored=head[1];
        }
    }
    err=mount_index(v);
    if (err) return err;
    /* В конце файла могут отсутствовать только свободные секторы */
    v->disk.value=v->table.header.sectors;
    if (stored>v->disk.value*SECTOR || !fits(&v->table,stored/SECTOR)) return FS_INVALID;
    d2_boot_record record;
    err=fs_io(v,D2_DISK_READ,0,1,&record);
    if (err) return err;
    if (!record.magic) {
        d2_boot_record empty={0};
        return memcmp(&empty,&record,sizeof(record))?FS_INVALID:0;
    }
    for (int i=1;i<fs_slots(v);i++) {
        FsEntry *f=fs_entry(v,i);
        if (f->type!=FS_FILE || f->runs[0].start!=record.first) continue;
        d2_boot_record actual;
        err=fs_record(v,i,&actual);
        return err?err:memcmp(&actual,&record,sizeof(record))?FS_INVALID:0;
    }
    return FS_INVALID;
}
#endif

static int publish(Volume *v,unsigned dirty) {
    FsHeader *h=&v->table.header;
    for (unsigned i=0;i<h->extra;i++) {
        if (!(dirty&(1u<<i))) continue;
        unsigned char *page=(unsigned char *)&v->table+(i+1)*FS_CHUNK;
        h->side^=1u<<i;
        h->checks[i]=sum(1,page,FS_CHUNK);
        int err=fs_io(v,D2_DISK_WRITE,page_sector(h,i),BANK,page);
        if (err) return err;
    }
    h->sum=0;
    h->sum=sum(1,&v->table,FS_CHUNK);
    return fs_io(v,D2_DISK_WRITE,(1+(h->revision&1))*BANK,BANK,&v->table);
}

int fs_format(Volume *v, const d2_device *device) {
    if (!(device->caps&D2_DISK_WRITABLE)) return FS_RO;
    int err=setup(v,device);
    if (err) return err;
    memset(&v->table,0,sizeof(v->table));
    err=fs_io(v,D2_DISK_WRITE,0,1,&v->table);
    if (!err) err=fs_io(v,D2_DISK_WRITE,2*BANK,BANK,&v->table);
    if (err) return err;
    v->table.header.magic=MAGIC;
    v->table.header.version=VERSION;
    v->table.header.sectors=device->value;
    err=publish(v,0);
    v->online=!err;
    return err;
}

static int mutable(Volume *v, FsEntry *e) {
    if (!v->online) return FS_CHANGED;
    if (!(v->disk.caps&D2_DISK_WRITABLE) || (e && e->type && e->flags&FS_SYSTEM)) return FS_RO;
    if (v->table.header.revision==~0u) return FS_FULL;
    return 0;
}

static int fits(const FsIndex *table,unsigned end) {
    for (unsigned i=0;i<(table->header.extra+1)*FS_PAGE-1;i++) {
        const FsEntry *e=&table->entries[i];
        if (!e->type) continue;
        for (int j=0;j<FS_RUNS && e->runs[j].count;j++)
            if (e->runs[j].start+e->runs[j].count>end) return 0;
    }
    return 1;
}

static int commit(Volume *v, int id, const FsEntry *next) {
    FsEntry *entry=fs_entry(v,id);
    if (!entry) return FS_INVALID;
    int err=mutable(v,entry);
    if (err) return err;
    FsEntry old=*entry;
    FsHeader header=v->table.header;
    *entry=*next;
    if (entry->type) entry->revision=header.revision+1;
    unsigned page=id/FS_PAGE;
    if (page>header.extra) {
        unsigned end=header.sectors-2*BANK*page;
        v->table.header.extra=page;
        if (header.sectors<=FS_FIRST+2*BANK*page ||
            !fits(&v->table,end) || (v->previous && !fits(v->previous,end))) {
            v->table.header=header;
            *entry=old;
            return FS_FULL;
        }
    }
    if (v->previous) return 0;
#ifdef D2_KERNEL
    if (v->disk.kind==D2_DEV_SHARED) err=share_publish(v,id,entry);
    else
#endif
    {
        v->table.header.revision++;
        err=publish(v,page?1u<<(page-1):0);
    }
    if (err) {
        *entry=old;
        v->table.header=header;
    }
    return err;
}

static int find(Volume *v, int parent, const char *name) {
    for (int i=1;i<fs_slots(v);i++) {
        FsEntry *e=fs_entry(v,i);
        if (e->type && e->parent==(unsigned)parent && same(e->name,name)) return i;
    }
    return FS_MISSING;
}

/* При заданном leaf возвращаем только родительский каталог */
static int walk(Volume *v, int dir, const char *p, char *leaf) {
    if (!v->online) return FS_CHANGED;
    if (!*p) return FS_MISSING;
    if (slash(*p)) dir=0;
    while (1) {
        while (slash(*p)) p++;
        FsEntry *e=fs_entry(v,dir);
        if (dir && (!e || !e->type)) return FS_MISSING;
        if (dir && e->type!=FS_DIR) return FS_NOT_DIR;
        if (!*p) return leaf?FS_INVALID:dir;
        char name[FS_NAMES];
        int n=0;
        while (*p && !slash(*p)) {
            if (n==FS_NAMES-1) return FS_LONG;
            name[n++]=*p++;
        }
        name[n]=0;
        if (leaf && !*p) {
            if (!fs_valid_name(name)) return FS_INVALID;
            strcpy(leaf,name);
            return dir;
        }
        if (same(name,"..")) dir=dir?(int)e->parent:0;
        else if (!same(name,".")) dir=find(v,dir,name);
        if (dir<0 || !*p) return dir;
    }
}

int fs_find(Volume *v, int cwd, const char *path) { return walk(v,cwd,path,0); }

int fs_path(Volume *v, int id, char *out, unsigned cap) {
    if (!v->online) return FS_CHANGED;
    if (cap<2) return FS_LONG;
    unsigned pos=cap-1;
    out[pos]=0;
    do {
        if (id) {
            FsEntry *e=fs_entry(v,id);
            if (!e || !e->type) return FS_MISSING;
            unsigned n=strlen(e->name);
            if (n>=pos) return FS_LONG;
            pos-=n;
            memcpy(out+pos,e->name,n);
            id=e->parent;
        }
        out[--pos]='/';
    } while (id);
    memmove(out,out+pos,cap-pos);
    return 0;
}

static int destination(Volume *v, int cwd, const char *path, FsEntry *out, int overwrite) {
    memset(out,0,sizeof(*out));
    int dir=walk(v,cwd,path,out->name);
    if (dir<0) return dir;
    out->parent=dir;
    int id=find(v,dir,out->name);
    if (id>0) {
        FsEntry *e=fs_entry(v,id);
        if (!overwrite) return FS_EXISTS;
        if (e->type!=FS_FILE) return FS_IS_DIR;
        int err=mutable(v,e);
        return err?err:id;
    }
    for (id=1;id<FS_SLOTS;id++) if (!fs_entry(v,id)->type) return id;
    return FS_CATALOG;
}

int fs_create(Volume *v, int cwd, const char *path, int type) {
    if (type!=FS_FILE && type!=FS_DIR) return FS_INVALID;
    FsEntry e;
    int id=destination(v,cwd,path,&e,0);
    if (id<0) return id;
    e.type=type;
    int err=commit(v,id,&e);
    return err?err:id;
}

int fs_remove(Volume *v, int id) {
    FsEntry *e=fs_entry(v,id);
    if (!e || !e->type) return FS_MISSING;
    if (e->type==FS_DIR) {
        for (int i=1;i<fs_slots(v);i++) {
            FsEntry *child=fs_entry(v,i);
            if (child->type && child->parent==(unsigned)id) return FS_NOT_EMPTY;
        }
    }
    FsEntry empty={0};
    return commit(v,id,&empty);
}

/* Оба имени меняются за одну публикацию корня, даже на разных страницах */
int fs_publish_file(Volume *v,int from,int to) {
    FsEntry *src=fs_entry(v,from),*dst=fs_entry(v,to);
    if (!src || !dst || src==dst || src->type!=FS_FILE || dst->type!=FS_FILE ||
        v->previous) return FS_INVALID;
    int err=mutable(v,src);
    if (!err) err=mutable(v,dst);
    if (err) return err;
#ifdef D2_KERNEL
    if (v->disk.kind==D2_DEV_SHARED) return share_replace(v,from,to);
#endif
    FsEntry a=*src,b=*dst;
    FsHeader header=v->table.header;
    dst->size=src->size;
    dst->revision=header.revision+1;
    dst->flags=0;
    memcpy(dst->runs,src->runs,sizeof(dst->runs));
    memset(src,0,sizeof(*src));
    v->table.header.revision++;
    unsigned changed=(1u<<(from/FS_PAGE))|(1u<<(to/FS_PAGE));
    err=publish(v,changed>>1);
    if (err) {
        v->table.header=header;
        *src=a;
        *dst=b;
    }
    return err;
}

int fs_rename(Volume *v, int id, int cwd, const char *path) {
    FsEntry *e=fs_entry(v,id);
    if (!e || !e->type) return FS_MISSING;
    FsEntry next=*e;
    int dir=walk(v,cwd,path,next.name);
    if (dir<0) return dir;
    int old=find(v,dir,next.name);
    if (old>0 && id!=old) return FS_EXISTS;
    if (!valid_parent(v,dir,id)) return FS_INVALID;
    next.parent=dir;
    next.flags&=~FS_MANAGED;
    return commit(v,id,&next);
}

static unsigned physical(const FsEntry *e, unsigned offset, unsigned *n) {
    for (int i=0;i<FS_RUNS;i++) {
        const FsRun *r=&e->runs[i];
        if (offset<r->count) {
            if (*n>r->count-offset) *n=r->count-offset;
            return r->start+offset;
        }
        offset-=r->count;
    }
    return 0;
}

static int read_bytes(Volume *v, int id, unsigned pos, void *data, unsigned bytes) {
    if (!v->online) return FS_CHANGED;
    FsEntry *e=fs_entry(v,id);
    if (!e || !e->type) return FS_MISSING;
    if (e->type!=FS_FILE) return FS_IS_DIR;
    if (pos>=e->size) return 0;
    if (bytes>e->size-pos) bytes=e->size-pos;
#ifdef D2_KERNEL
    if (v->disk.kind==D2_DEV_SHARED) return share_read(v,id,pos,data,bytes);
#endif
    unsigned done=0;
    unsigned char *p=data;
    while (done<bytes) {
        unsigned offset=pos%SECTOR;
        unsigned n=(bytes-done)/SECTOR;
        if (n>BANK) n=BANK;
        int part=offset || !n;
        if (part) n=1;
        unsigned block=physical(e,pos/SECTOR,&n);
        if (!block) return FS_IO;
        unsigned char tmp[SECTOR];
        int err=fs_io(v,D2_DISK_READ,block,n,part?tmp:p+done);
        if (err) return err;
        unsigned got=n*SECTOR-offset;
        if (got>bytes-done) got=bytes-done;
        if (part) memcpy(p+done,tmp+offset,got);
        done+=got;
        pos+=got;
    }
    return done;
}

int fs_read(Volume *v,int id,unsigned pos,void *data,unsigned bytes) {
    FsEntry *e=fs_entry(v,id);
    if (e && (e->flags&FS_PRIVATE)) return FS_RO;
    return read_bytes(v,id,pos,data,bytes);
}

int fs_read_private(Volume *v,int id,void *data,unsigned bytes) {
    FsEntry *e=fs_entry(v,id);
    if (!e || e->flags!=(FS_SYSTEM|FS_PRIVATE) || e->size!=bytes) return FS_INVALID;
    return read_bytes(v,id,0,data,bytes);
}

unsigned fs_free(Volume *v) {
    if (!v->online) return 0;
    if (v->disk.kind==D2_DEV_SHARED) {
        unsigned bytes=v->disk.value*SECTOR;
        for (int i=1;i<fs_slots(v);i++) bytes-=fs_entry(v,i)->size;
        return bytes;
    }
    unsigned n=data_end(&v->table.header)-FS_FIRST;
    for (int i=1;i<fs_slots(v);i++) {
        FsEntry *e=fs_entry(v,i);
        if (e->type) n-=sectors(e->size);
    }
    return n*SECTOR;
}

/* Свободный хвост ограничивает, сколько ещё страниц каталога можно добавить */
unsigned fs_free_entries(Volume *v) {
    if (!v->online) return 0;
    unsigned end=FS_FIRST+1,used=1;
    for (int i=1;i<fs_slots(v);i++) {
        FsEntry *e=fs_entry(v,i);
        if (!e->type) continue;
        used++;
        for (int j=0;j<FS_RUNS && e->runs[j].count;j++) {
            unsigned last=e->runs[j].start+e->runs[j].count;
            if (last>end) end=last;
        }
    }
    unsigned extra=(v->table.header.sectors-end)/(2*BANK);
    if (extra>=FS_PAGES) extra=FS_PAGES-1;
    return (extra+1)*FS_PAGE-used;
}

/* В черновике не перезаписываем данные, пока их использует опубликованный индекс */
static unsigned gap(Volume *v, unsigned *cursor) {
    for (;;) {
        unsigned begin=*cursor, end=data_end(&v->table.header);
        for (const FsIndex *index=&v->table; index; index=index==v->previous?NULL:v->previous) {
            unsigned count=(index->header.extra+1)*FS_PAGE-1;
            for (unsigned i=0;i<count;i++) {
                const FsEntry *e=&index->entries[i];
                if (!e->type) continue;
                for (int j=0;j<FS_RUNS && e->runs[j].count;j++) {
                    const FsRun *r=&e->runs[j];
                    // Смежные занятые участки пропускаем за один обход индекса
                    if (r->start>*cursor) {
                        if (end>r->start) end=r->start;
                    } else if (r->start+r->count>*cursor) *cursor=r->start+r->count;
                }
            }
        }
        if (*cursor==begin) return end-begin;
    }
}

static int append(FsEntry *e, unsigned start, unsigned count) {
    if (!count) return 0;
    for (int i=0;i<FS_RUNS;i++) {
        FsRun *r=&e->runs[i];
        if (!r->count) {
            r->start=start;
            r->count=count;
            return 0;
        }
        if (r->start+r->count==start && (i==FS_RUNS-1 || !e->runs[i+1].count)) {
            r->count+=count;
            return 0;
        }
    }
    return FS_FULL;
}

static int keep(FsEntry *next, const FsEntry *old, unsigned start, unsigned end) {
    while (start<end) {
        unsigned n=end-start;
        unsigned block=physical(old,start,&n);
        if (!block || append(next,block,n)) return FS_FULL;
        start+=n;
    }
    return 0;
}

static int reserve(Volume *v, FsEntry *e, unsigned count) {
    unsigned cursor=FS_FIRST;
    /* Сначала ищем один непрерывный участок, затем пробуем несколько */
    while (count) {
        unsigned n=gap(v,&cursor);
        if (n>=count) return append(e,cursor,count);
        if (!n) break;
        cursor+=n;
    }
    cursor=FS_FIRST;
    while (count) {
        unsigned n=gap(v,&cursor);
        if (!n) return FS_FULL;
        if (n>count) n=count;
        if (append(e,cursor,n)) return FS_FULL;
        cursor+=n;
        count-=n;
    }
    return 0;
}

/* Один алгоритм для копирования между томами, полной замены и изменения диапазона */
static int update(Volume *v, int id, FsEntry *next, Volume *src, int from,
                  unsigned pos, const unsigned char *data, unsigned bytes) {
    int err=mutable(v,fs_entry(v,id));
    if (err) return err;
    FsEntry *old=src?fs_entry(src,from):0;
    unsigned length=old?old->size:0;
    unsigned limit=(v->disk.value-(v->disk.kind==D2_DEV_SHARED?0:FS_FIRST))*SECTOR;
    if (length>limit || pos>limit || bytes>limit-pos) return FS_FULL;
    next->size=length>pos+bytes?length:pos+bytes;
    next->type=FS_FILE;
    next->flags&=~FS_MANAGED;
#ifdef D2_KERNEL
    if (v->disk.kind==D2_DEV_SHARED) {
        err=share_stage(v,id,src,from,pos,data,bytes);
        if (!err) err=commit(v,id,next);
        if (err) share_cancel(v);
        return err;
    }
#endif
    unsigned total=sectors(next->size);
    unsigned first=0, end=total;
    memset(next->runs,0,sizeof(next->runs));
    if (v==src && id==from && data) {
        first=(pos<length?pos:length)/SECTOR;
        end=sectors(pos+bytes);
        if (keep(next,old,0,first) || reserve(v,next,end-first) || keep(next,old,end,total)) {
            /* При нехватке записей о диапазонах один раз собираем файл заново */
            first=0;
            end=total;
            memset(next->runs,0,sizeof(next->runs));
        } else total=0;
    }
    if (total && reserve(v,next,total)) return FS_FULL;
    while (first<end) {
        unsigned n=end-first;
        if (n>BANK) n=BANK;
        unsigned block=physical(next,first,&n);
        if (!block) return FS_IO;
        unsigned begin=first*SECTOR, stop=begin+n*SECTOR;
        unsigned char *buf=v->buf;
        if (begin>=pos && stop<=pos+bytes) {
            buf=(unsigned char *)data+(begin-pos);
        } else {
            memset(buf,0,n*SECTOR);
            if (begin<length) {
                int got=fs_read(src,from,begin,buf,n*SECTOR);
                if (got<0) return got;
            }
            unsigned a=begin>pos?begin:pos, b=stop<pos+bytes?stop:pos+bytes;
            if (a<b) memcpy(buf+(a-begin),data+(a-pos),b-a);
        }
        err=fs_io(v,D2_DISK_WRITE,block,n,buf);
        if (err) return err;
        first+=n;
    }
    return commit(v,id,next);
}

int fs_write(Volume *v, int id, unsigned pos, const void *buf, unsigned bytes) {
    FsEntry *e=fs_entry(v,id);
    if (!e || !e->type) return FS_MISSING;
    if (e->type!=FS_FILE) return FS_IS_DIR;
    if (!bytes) return 0;
    FsEntry next=*e;
    int err=update(v,id,&next,v,id,pos,buf,bytes);
    return err?err:(int)bytes;
}

int fs_replace(Volume *v, int cwd, const char *path, const void *buf, unsigned bytes) {
    FsEntry next;
    int id=destination(v,cwd,path,&next,1);
    if (id<0) return id;
    int err=update(v,id,&next,0,0,0,buf,bytes);
    return err?err:id;
}

int fs_copy(Volume *src, int id, Volume *dst, int cwd, const char *path) {
    if (!src->online) return FS_CHANGED;
    FsEntry *e=fs_entry(src,id);
    if (!e || !e->type) return FS_MISSING;
    if (e->type!=FS_FILE) return FS_IS_DIR;
    if (e->flags&FS_PRIVATE) return FS_RO;
    FsEntry next;
    int target=destination(dst,cwd,path,&next,1);
    if (target<0) return target;
    if (src==dst && id==target) return FS_INVALID;
    int err=update(dst,target,&next,src,id,0,0,0);
    return err?err:target;
}

int fs_protect(Volume *v,int id,unsigned extra) {
    FsEntry *e=fs_entry(v,id);
    if (!e || e->type!=FS_FILE || (extra!=0 && extra!=FS_TOOL && extra!=FS_MANAGED)) return FS_INVALID;
    FsEntry next=*e;
    next.flags=extra==FS_MANAGED?extra:FS_SYSTEM|extra;
    return commit(v,id,&next);
}

int fs_record(Volume *v,int id,d2_boot_record *out) {
    FsEntry *e=fs_entry(v,id);
    if (!e || e->type!=FS_FILE || e->runs[1].count || e->size<17 || e->size>D2_BOOT_MAX)
        return FS_INVALID;
    d2_boot_record record={0};
    record.magic=D2_BOOT_MAGIC;
    record.version=1;
    record.first=e->runs[0].start;
    record.bytes=e->size;
    record.checksum=1;
    for (unsigned pos=0;pos<e->size;pos+=FS_CHUNK) {
        int n=fs_read(v,id,pos,v->buf,FS_CHUNK);
        if (n<0) return n;
        if (!pos && memcmp(v->buf,"D2IR",4)) return FS_INVALID;
        record.checksum=sum(record.checksum,v->buf,n);
    }
    *out=record;
    return 0;
}

int fs_boot(Volume *v,int id) {
    d2_boot_record record;
    int err=fs_record(v,id,&record);
    if (!err) err=fs_protect(v,id,0);
    return err?err:fs_io(v,D2_DISK_WRITE,0,1,&record);
}

/* Не публикуем отдельные операции пакета. Старый индекс защищает занятые секторы */
void fs_begin(Volume *draft,const Volume *live) {
    *draft=*live;
    draft->previous=&live->table;
}

int fs_commit(Volume *live,Volume *draft,int kernel) {
    if (draft->previous!=&live->table || !live->online || !draft->online ||
        draft->table.header.revision!=live->table.header.revision) return FS_CHANGED;
    int err=mutable(live,NULL);
    if (err) return err;
#ifdef D2_KERNEL
    if (live->disk.kind==D2_DEV_SHARED) {
        if (kernel || draft->disk.generation!=live->disk.generation) return FS_CHANGED;
        err=share_publish(draft,0,NULL);
        if (!err) {
            live->table=draft->table;
            memcpy(live->sharedId,draft->sharedId,sizeof(live->sharedId));
        }
        return err;
    }
#endif
    d2_boot_record record;
    FsHeader *h=&draft->table.header;
    if (kernel) {
        err=fs_record(draft,kernel,&record);
        if (err) return err;
        fs_entry(draft,kernel)->flags=FS_SYSTEM;
        fs_entry(draft,kernel)->revision=h->revision+1;
        h->boot_start=record.first;
        h->boot_bytes=record.bytes;
        h->boot_sum=record.checksum;
    }
    h->revision++;
    err=publish(draft,~0u);
    // Переход на новое ядро и новый набор файлов выполняет одна запись сектора 0
    if (!err && kernel) err=fs_io(draft,D2_DISK_WRITE,0,1,&record);
    if (err) return err;
    live->table=draft->table;
    return 0;
}

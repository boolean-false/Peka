#include "system.h"
#include <d2_batch.h>
#include <d2_app.h>
#include "bundle.h"

/* Поддерево переносится за одну транзакцию. Один занятый файл отменяет её целиком */
int directory_tree(Volume *v,int root,const d2_call *r,d2_tree *tree) {
    int remove=r->op==D2_UNLINK,keep=r->flags==D2_UNLINK_CHILDREN;
    if (remove && (!root || v->disk.generation!=r->fd || v->table.header.revision!=r->pos))
        return root?FS_CHANGED:FS_RO;
    if (keep && fs_entry(v,root)->type!=FS_DIR) return FS_NOT_DIR;
    unsigned char state[FS_SLOTS];
    memset(state,0,sizeof(state));
    state[0]=1;
    state[root]=2;
    int n=fs_slots(v);
    *tree=(d2_tree){v->disk.generation,v->table.header.revision,0,0};
    for (int i=1;i<n;i++) {
        FsEntry *e=fs_entry(v,i);
        if (!e->type) continue;
        int p=i;
        while (!state[p]) p=fs_entry(v,p)->parent;
        unsigned char mark=state[p];
        for (p=i;!state[p];p=fs_entry(v,p)->parent) state[p]=mark;
        if (mark!=2 || (i==root && keep)) continue;
        if (remove && (e->flags&FS_SYSTEM)) return FS_RO;
        if (remove && in_use(v,i,1)) return FS_BUSY;
        tree->count++;
        tree->bytes+=e->size;
    }
    if (!remove || !tree->count) return 0;
    Volume *draft=malloc(sizeof(*draft));
    if (!draft) return FS_KERNEL_MEMORY;
    fs_begin(draft,v);
    for (int i=1;i<n;i++)
        if (state[i]==2 && (!keep || i!=root)) memset(fs_entry(draft,i),0,sizeof(FsEntry));
    int rc=fs_commit(v,draft,0);
    free(draft);
    return rc;
}

static int validate_image(Volume *src,int id) {
    FsEntry *e=fs_entry(src,id);
    if (e->size<17 || e->size>D2_BOOT_MAX) return FS_INVALID;
    void *binary=malloc(e->size);
    if (!binary) return FS_KERNEL_MEMORY;
    int n=fs_read(src,id,0,binary,e->size);
    int rc=n<0?n:n!=(int)e->size?FS_IO:d2_validate(binary,e->size)<0?-8:0;
    free(binary);
    return rc;
}

int save_sources(const d2_call *r,const void *data) {
    Volume *v=&volumes[C];
    if (refresh(C) || v->disk.generation!=r->fd || v->table.header.revision!=r->pos) return FS_CHANGED;
    return save_settings(v,"/sys/sources.dat",data,r->input,FS_SYSTEM);
}

int save_settings(Volume *v,const char *path,const void *data,unsigned bytes,unsigned flags) {
    int id=fs_find(v,0,path);
    if (id!=FS_MISSING) {
        if (id<1 || fs_entry(v,id)->flags!=flags) return FS_RO;
        if (in_use(v,id,1)) return FS_BUSY;
    }
    Volume *draft=malloc(sizeof(*draft));
    if (!draft) return FS_KERNEL_MEMORY;
    fs_begin(draft,v);
    if (id>0) fs_entry(draft,id)->flags=0;
    id=fs_replace(draft,0,path,data,bytes);
    if (id>0) {
        fs_entry(draft,id)->flags=flags;
        id=fs_commit(v,draft,0);
    }
    free(draft);
    return id;
}

/* Сведения об издателе не переносятся при копировании папки на другой ПК */
static int publisher(Volume *v,Volume *draft,const AppInstall *app) {
    if (!app->id[0]) return *app->publisher.key?FS_INVALID:0;
    if (app->id[APP_ID-1] || !fs_valid_name(app->id)) return FS_INVALID;
    char path[LINE];
    snprintf(path,sizeof(path),"/sys/key-%s",app->id);
    int id=fs_find(v,0,path);
    if (id!=FS_MISSING) {
        if (id<1) return FS_INVALID;
        FsEntry *e=fs_entry(v,id);
        Publisher old;
        if (e->flags!=FS_SYSTEM || e->size!=sizeof(old) ||
            fs_read(v,id,0,&old,sizeof(old))!=sizeof(old) ||
            memcmp(old.key,app->publisher.key,sizeof(old.key)) ||
            memcmp(old.url,app->publisher.url,sizeof(old.url))) return FS_RO;
        if (in_use(v,id,1)) return FS_BUSY;
        fs_entry(draft,id)->flags=0;
    }
    if (!*app->publisher.key) return 0;
    id=fs_replace(draft,0,path,&app->publisher,sizeof(app->publisher));
    if (id<0) return id;
    fs_entry(draft,id)->flags=FS_SYSTEM;
    return 0;
}

/* Снимаем только файлы поставки. Сохранения и другие добавленные файлы оставляем */
static int clear_app(Volume *v,Volume *draft,int root) {
    int n=fs_slots(v);
    for (int i=1;i<n;i++) {
        FsEntry *e=fs_entry(v,i);
        if (!e->type) continue;
        int p=i;
        while (p && p!=root) p=fs_entry(v,p)->parent;
        if (!p) continue;
        if (in_use(v,i,1)) return FS_BUSY;
        if (e->flags&FS_SYSTEM) return FS_RO;
        if (e->flags&FS_MANAGED) memset(fs_entry(draft,i),0,sizeof(FsEntry));
    }
    return 0;
}

static int app_files(Volume *src,int from,Volume *draft,int parent,int depth,int managed) {
    if (depth>16) return FS_LONG;
    for (int i=1;i<fs_slots(src);i++) {
        FsEntry *e=fs_entry(src,i);
        if (!e->type || e->parent!=(unsigned)from) continue;
        if (e->flags) return FS_RO;
        int id;
        if (e->type==FS_DIR) {
            id=fs_find(draft,parent,e->name);
            if (id==FS_MISSING) id=fs_create(draft,parent,e->name,FS_DIR);
            if (id<0) return id;
            if (fs_entry(draft,id)->type!=FS_DIR) return FS_NOT_DIR;
            int err=app_files(src,i,draft,id,depth+1,managed);
            if (err) return err;
        } else {
            /* После clear_app остались только файлы игрока */
            if (fs_find(draft,parent,e->name)!=FS_MISSING) return FS_EXISTS;
            id=fs_copy(src,i,draft,parent,e->name);
            if (id<0) return id;
            if (managed) fs_entry(draft,id)->flags=FS_MANAGED;
        }
    }
    return 0;
}

int import_app_image(Volume *src,const d2_call *r,const void *data) {
    const AppInstall *app=data;
    Volume *v=&volumes[C];
    if (r->input!=sizeof(*app) || app->name[FS_NAMES-1] || app->entry[FS_NAMES-1] ||
        !fs_valid_name(app->name) || !fs_valid_name(app->entry) || src->table.header.boot_start ||
        fs_find(src,0,"package.app")<1) return FS_INVALID;
    if (refresh(C) || v->disk.generation!=r->pos || v->table.header.revision!=app->revision) return FS_CHANGED;
    int apps=fs_find(v,0,"apps"),main=fs_find(src,0,app->entry);
    if (apps<1 || main<1 || fs_entry(src,main)->type!=FS_FILE) return FS_INVALID;
    int id=fs_find(v,apps,app->name);
    if (id!=FS_MISSING && (id<1 || fs_entry(v,id)->type!=FS_DIR || !app->replace)) return FS_EXISTS;
    if (app->replace && (id<1 || fs_find(v,id,"package.app")<1)) return FS_CHANGED;
    int err=0;
    if (d2_lua_path(app->entry)) {
        unsigned size=fs_entry(src,main)->size;
        if (!size) return FS_INVALID;
        for (unsigned pos=0;pos<size;) {
            int n=fs_read(src,main,pos,src->buf,FS_CHUNK);
            if (n<=0) return n<0?n:FS_IO;
            if ((!pos && src->buf[0]==27) || memchr(src->buf,0,n)) return FS_INVALID;
            pos+=n;
        }
    } else err=validate_image(src,main);
    if (err) return err;
    Volume *draft=malloc(sizeof(*draft));
    if (!draft) return FS_KERNEL_MEMORY;
    fs_begin(draft,v);
    if (id>0) err=clear_app(v,draft,id);
    else {
        id=fs_create(draft,apps,app->name,FS_DIR);
        if (id<0) err=id;
    }
    if (!err) err=publisher(v,draft,app);
    if (!err) err=app_files(src,0,draft,id,0,1);
    /* Рабочие примеры создаём один раз. В следующих выпусках меняется только копия в Dev */
    if (!err && !strcmp(app->id,"peka.dev") && fs_find(v,0,"ex")==FS_MISSING) {
        int samples=fs_find(src,0,"ex");
        if (samples>0 && fs_entry(src,samples)->type==FS_DIR) {
            int dest=fs_create(draft,0,"ex",FS_DIR);
            err=dest<0?dest:app_files(src,samples,draft,dest,0,0);
        }
    }
    if (!err) err=fs_commit(v,draft,0);
    free(draft);
    return err;
}

static int validate(Volume *src,const d2_batch *b) {
    for (unsigned i=0;i<b->count;i++) {
        const d2_entry *item=&b->items[i];
        if (item->parent>i || (item->parent && b->items[item->parent-1].source) ||
            !memchr(item->name,0,FS_NAMES) || !fs_valid_name(item->name)) return FS_INVALID;
        if (!item->source) continue;
        FsEntry *e=fs_entry(src,item->source);
        if (!e || e->type!=FS_FILE) return FS_MISSING;
        if (e->flags&FS_PRIVATE) return FS_RO;
        if (!src->backing && in_use(src,item->source,0)) return FS_BUSY;
        const char *suffix=strrchr(e->name,'.');
        if (b->boot && ((e->flags&FS_SYSTEM) ||
            (e->flags && suffix && !strcasecmp(suffix,".d2")))) {
            int err=validate_image(src,item->source);
            if (err) return err;
        }
    }
    if (b->boot) {
        d2_boot_record record,actual;
        int id=b->items[b->boot-1].source;
        if (!id || !(fs_entry(src,id)->flags&FS_SYSTEM) ||
            fs_io(src,D2_DISK_READ,0,1,&record) || fs_record(src,id,&actual) ||
            memcmp(&record,&actual,sizeof(record))) return FS_INVALID;
    }
    return 0;
}

/* При восстановлении не занимаем свободные секторы под копии исправных программ */
static int matches(Volume *src,int from,Volume *dst,int to) {
    FsEntry *a=fs_entry(src,from),*b=fs_entry(dst,to);
    if (a->flags!=b->flags || a->size!=b->size) return 0;
    for (unsigned off=0;off<a->size;off+=FS_CHUNK) {
        unsigned n=a->size-off;
        if (n>FS_CHUNK) n=FS_CHUNK;
        if (fs_read(src,from,off,src->buf,n)!=(int)n ||
            fs_read(dst,to,off,dst->buf,n)!=(int)n) return FS_IO;
        if (memcmp(src->buf,dst->buf,n)) return 0;
    }
    return 1;
}

static int apply(Volume *src,Volume *dst,Volume *draft,const d2_batch *b,unsigned mode) {
    int ids[FS_SLOTS];
    ids[0]=fs_find(dst,0,b->target);
    if (ids[0]<0) return ids[0];
    if (ids[0] && fs_entry(dst,ids[0])->type!=FS_DIR) return FS_NOT_DIR;
    fs_begin(draft,dst);
    for (unsigned i=1;i<=b->count;i++) {
        const d2_entry *item=&b->items[i-1];
        int parent=ids[item->parent],id=fs_find(draft,parent,item->name);
        if (id<0 && id!=FS_MISSING) return id;
        if (!item->source) {
            if (id==FS_MISSING) id=fs_create(draft,parent,item->name,FS_DIR);
            if (id<0) return id;
            if (fs_entry(draft,id)->type!=FS_DIR) return FS_NOT_DIR;
        } else {
            FsEntry *e=fs_entry(src,item->source);
            if (mode>=D2_UPGRADE && i==b->boot &&
                (id<1 || !(fs_entry(draft,id)->flags&FS_SYSTEM))) return FS_INVALID;
            if (id!=FS_MISSING) {
                FsEntry *current=fs_entry(draft,id);
                if (current->type!=FS_FILE) return FS_IS_DIR;
                if (current->flags&FS_PRIVATE) return FS_RO;
                if (mode>=D2_UPGRADE) {
                    // Настройки и документы не входят в обновление системных файлов
                    if (!e->flags) { ids[i]=id; continue; }
                    if (mode==D2_REPAIR) {
                        int same=matches(src,item->source,draft,id);
                        if (same<0) return same;
                        if (same) { ids[i]=id; continue; }
                    }
                } else if (mode!=D2_MERGE || src==dst || current->flags) return FS_EXISTS;
                if (in_use(dst,id,1)) return FS_BUSY;
                current->flags=0;
            }
            id=fs_copy(src,item->source,draft,parent,item->name);
            if (id<0) return id;
            if (mode!=D2_MERGE) fs_entry(draft,id)->flags=e->flags;
        }
        ids[i]=id;
    }
    return fs_commit(dst,draft,b->boot?ids[b->boot]:0);
}

int transfer(const d2_call *r,const void *data,Volume *image) {
    const d2_batch *b=data;
    unsigned header=sizeof(*b)-sizeof(b->items),mode=r->flags;
    if (mode>D2_REPAIR || r->input<header || !b->count || b->count>D2_BATCH_MAX ||
        r->input!=header+b->count*sizeof(d2_entry) || b->from>=VOLUMES || b->to>=VOLUMES ||
        b->boot>b->count || !!b->boot!=!!mode || !memchr(b->target,0,LINE)) return FS_INVALID;
    if (mode && (b->from!=A || b->to!=C || strcmp(b->target,"/"))) return FS_RO;
    if (image && (mode!=D2_UPGRADE || b->from!=A || b->to!=C)) return FS_RO;
    int err=image?0:refresh(b->from);
    if (err) return err;
    Volume *src=image?image:&volumes[b->from],*dst=&volumes[b->to];
    if (src->disk.generation!=r->fd || src->table.header.revision!=b->revision) return FS_CHANGED;
    if (mode==D2_REBUILD && (int)src->disk.handle!=d2_boot_device()) return FS_RO;
    err=validate(src,b);
    if (err) return err;
    Volume *draft=malloc(sizeof(*draft));
    if (!draft) return FS_KERNEL_MEMORY;
    err=mode==D2_REBUILD?reformat(b->to,r->pos):refresh(b->to);
    if (!err && dst->disk.generation!=r->pos) err=FS_CHANGED;
    if (!err) err=apply(src,dst,draft,b,mode);
    share_cancel(draft);
    free(draft);
    return err;
}

/* У копирования одна незавершённая публикация на ПК. Рабочая таблица занимает
   память только между первым блоком и завершением операции */
typedef struct {
    Volume draft;
    unsigned from,to,generation,revision,count,index,offset,bytes,done;
    int owner;
    unsigned short src[D2_BATCH_MAX],dst[D2_BATCH_MAX];
} Copy;

static Copy *work;

void cancel_copy(int owner) {
    if (work && work->owner==owner) {
        share_cancel(&work->draft);
        free(work);
        work=NULL;
    }
}

static int prepare_copy(Copy *c,const d2_batch *b,const d2_call *r) {
    unsigned header=sizeof(*b)-sizeof(b->items);
    if (r->input<header || !b->count || b->count>D2_BATCH_MAX || b->boot ||
        r->input!=header+b->count*sizeof(d2_entry) || b->from>=VOLUMES ||
        b->to>=VOLUMES || !memchr(b->target,0,LINE)) return FS_INVALID;
    Volume *src=volumes+b->from,*dst=volumes+b->to;
    if (refresh(b->from) || refresh(b->to) || src->disk.generation!=r->fd ||
        src->table.header.revision!=b->revision || dst->disk.generation!=r->pos) return FS_CHANGED;
    if (!(dst->disk.caps&D2_DISK_WRITABLE)) return FS_RO;
    int rc=validate(src,b);
    if (rc) return rc;
    int root=fs_find(dst,0,b->target);
    if (root<0) return root;
    if (root && fs_entry(dst,root)->type!=FS_DIR) return FS_NOT_DIR;
    fs_begin(&c->draft,dst);
    c->from=b->from;
    c->to=b->to;
    c->generation=r->fd;
    c->revision=b->revision;
    for (unsigned i=0;i<b->count;i++) {
        const d2_entry *e=b->items+i;
        int dir=e->parent?c->dst[e->parent-1]:root;
        int id=fs_find(&c->draft,dir,e->name);
        if (id==FS_MISSING) id=fs_create(&c->draft,dir,e->name,e->source?FS_FILE:FS_DIR);
        else if (id>0) {
            if (r->flags!=D2_COPY_REPLACE) return FS_EXISTS;
            FsEntry *old=fs_entry(&c->draft,id);
            if ((old->type==FS_FILE)!=!!e->source) return FS_EXISTS;
            if (e->source) {
                if (old->flags&(FS_SYSTEM|FS_TOOL)) return FS_RO;
                if (in_use(dst,id,1)) return FS_BUSY;
                if (src==dst && e->source==id) return FS_INVALID;
                id=fs_replace(&c->draft,dir,e->name,NULL,0);
            }
        }
        if (id<=0) return id?id:FS_INVALID;
        c->src[i]=e->source;
        c->dst[i]=id;
        if (e->source) {
            unsigned bytes=fs_entry(src,e->source)->size;
            if (bytes>dst->disk.value*512-c->bytes) return FS_FULL;
            c->bytes+=bytes;
        }
    }
    c->count=b->count;
    return 0;
}

static int advance_copy(Copy *c) {
    Volume *src=volumes+c->from,*dst=volumes+c->to;
    if (refresh(c->from) || refresh(c->to) || src->disk.generation!=c->generation ||
        dst->disk.generation!=c->draft.disk.generation) return FS_CHANGED;
    /* Другой процесс мог изменить размещение свободных секторов между вызовами */
    if (src->table.header.revision!=c->revision ||
        dst->table.header.revision!=c->draft.table.header.revision) return FS_BUSY;
    for (int step=0;step<4 && c->index<c->count;step++) {
        int from=c->src[c->index],to=c->dst[c->index];
        unsigned size=from?fs_entry(src,from)->size:0;
        if (size>c->offset) {
            if (in_use(src,from,0)) return FS_BUSY;
            unsigned n=size-c->offset;
            if (n>FS_CHUNK) n=FS_CHUNK;
            if (fs_read(src,from,c->offset,src->buf,n)!=(int)n) return FS_IO;
            int rc=fs_write(&c->draft,to,c->offset,src->buf,n);
            if (rc!=(int)n) return rc<0?rc:FS_IO;
            c->done+=n;
            c->offset+=n;
        }
        if (c->offset==size) { c->index++; c->offset=0; }
    }
    if (c->index<c->count) return 1+(int)(998.0*(c->done+c->index)/(c->bytes+c->count));
    for (unsigned i=0;i<c->count;i++)
        if (c->src[i] && in_use(dst,c->dst[i],1)) return FS_BUSY;
    return fs_commit(dst,&c->draft,0);
}

int copy_batch(const d2_call *r,const void *data,int owner) {
    int rc=0;
    if (r->flags==D2_COPY_BEGIN || r->flags==D2_COPY_REPLACE) {
        if (work) return FS_BUSY;
        work=calloc(1,sizeof(Copy));
        if (!work) return FS_KERNEL_MEMORY;
        work->owner=owner;
        rc=prepare_copy(work,data,r);
    } else if (!work || work->owner!=owner || r->input ||
               (r->flags!=D2_COPY_MORE && r->flags!=D2_COPY_CANCEL)) return FS_INVALID;
    if (!rc && r->flags!=D2_COPY_CANCEL) rc=advance_copy(work);
    if (rc<=0) cancel_copy(owner);
    return rc;
}

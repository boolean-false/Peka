#ifndef PEKA_BATCH_H
#define PEKA_BATCH_H

#include <d2_os.h>
#include <string.h>

/* Номера исходных файлов выдаёт d2_next. Нулевой source создаёт папку.
   parent указывает на ранее добавленную папку, 0 означает корень назначения. */
enum { D2_MERGE=0, D2_REBUILD=1, D2_UPGRADE=2, D2_REPAIR=3, D2_BATCH_MAX=511 };
enum { D2_COPY_BEGIN=4, D2_COPY_REPLACE, D2_COPY_MORE, D2_COPY_CANCEL };
typedef struct {
    unsigned short source,parent;
    char name[48];
} d2_entry;
typedef struct {
    unsigned from,to,revision,boot,count;
    char target[256];
    d2_entry items[D2_BATCH_MAX];
} d2_batch;

_Static_assert(sizeof(d2_batch)<=D2_CALL_MAX,"d2_batch");

static inline int d2_batch_begin(d2_batch *b,unsigned from,unsigned to,unsigned revision,const char *target) {
    if (strlen(target)>=sizeof(b->target)) return -36;
    b->from=from;
    b->to=to;
    b->revision=revision;
    b->count=b->boot=0;
    strcpy(b->target,target);
    return 0;
}

static inline int d2_batch_add(d2_batch *b,unsigned source,unsigned parent,const char *name) {
    if (b->count>=D2_BATCH_MAX) return -28;
    if (parent>b->count || source>65535 || !*name) return -22;
    if (strlen(name)>=48) return -36;
    d2_entry *e=&b->items[b->count++];
    e->source=source;
    e->parent=parent;
    strcpy(e->name,name);
    return b->count;
}

/* Оба поколения фиксируются до запроса подтверждения у пользователя */
static inline int d2_batch_apply(const d2_batch *b,unsigned src,unsigned dst,unsigned mode) {
    if (b->count>D2_BATCH_MAX) return -22;
    unsigned n=sizeof(*b)-sizeof(b->items)+b->count*sizeof(d2_entry);
    return d2_request(D2_IMPORT,src,dst,mode,b,n,0);
}

/* Положительное число - выполненная доля в тысячных, 0 - публикация или отмена */
static inline int d2_copy_step(int cancel) {
    return d2_request(D2_IMPORT,0,0,cancel?D2_COPY_CANCEL:D2_COPY_MORE,NULL,0,0);
}

#endif

/* Срок жизни синтаксического дерева - один запуск CC. Блоки освобождает ОС */
#undef malloc
#undef calloc
#undef realloc
#undef free
#include "object.h"

static Byte *next;
static size_t available;

void *cc_alloc(size_t bytes) {
    if (bytes>64u*1024*1024) fail("Превышен размер блока CC");
    size_t n=((bytes?bytes:1)+2*sizeof(size_t)-1)&~(sizeof(size_t)-1);
    if (n>available) {
        size_t chunk=n>65536?n:65536;
        Byte *mem=malloc(chunk);
        if (!mem) fail("CC: не хватило памяти. Разделите исходник на модули");
        if (n>65536) {
            *(size_t *)mem=bytes;
            return mem+sizeof(size_t);
        }
        next=mem;
        available=chunk;
    }
    Byte *p=next;
    next+=n;
    available-=n;
    *(size_t *)p=bytes;
    return p+sizeof(size_t);
}

void *cc_zeros(size_t count,size_t size) {
    if (size && count>67108864u/size) fail("Слишком большой массив");
    size_t n=count*size;
    return memset(cc_alloc(n),0,n);
}
void *cc_resize(void *p,size_t n) {
    if (!p) return cc_alloc(n);
    size_t used=((size_t *)p)[-1];
    if (n<=used) return p;
    return memcpy(cc_alloc(n),p,used);
}
void cc_free(void *p) { (void)p; }

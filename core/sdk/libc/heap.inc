/* Блоки расположены подряд. Свободные соседи объединяются сразу */
typedef struct Block {
    size_t size;
    unsigned used;
    struct Block *prev, *next;
} Block;
_Static_assert(sizeof(Block) == 16, "Размер заголовка блока");
static Block *heap;

static void merge(Block *b) {
    Block *next = b->next;
    if (!next || next->used) return;
    b->size += sizeof(Block) + next->size;
    b->next = next->next;
    if (b->next) b->next->prev = b;
}

static void split(Block *b, size_t size) {
    if (b->size - size < sizeof(Block) + 16) return;
    Block *tail = (Block *)((unsigned char *)(b + 1) + size);
    tail->size = b->size - size - sizeof(Block);
    tail->used = 0;
    tail->prev = b;
    tail->next = b->next;
    if (tail->next) tail->next->prev = tail;
    b->size = size;
    b->next = tail;
    merge(tail);
}

static size_t padded(size_t size) {
    if (!size) size = 1;
    if (size > __d2_heap_size()) return 0;
    return (size + 15) & ~(size_t)15;
}

static void *exhausted(void) {
    errno = ENOMEM;
    return NULL;
}

void *malloc(size_t size) {
    size = padded(size);
    if (!size || __d2_heap_size() < sizeof(Block) + size) return exhausted();
    if (!heap) {
        heap = (Block *)(uintptr_t)__d2_heap_base();
        heap->size = __d2_heap_size() - sizeof(Block);
        heap->used = 0;
        heap->prev = heap->next = NULL;
    }
    for (Block *b = heap; b; b = b->next) {
        if (b->used || b->size < size) continue;
        split(b, size);
        b->used = 1;
        return b + 1;
    }
    return exhausted();
}

void free(void *ptr) {
    if (!ptr) return;
    Block *b = (Block *)ptr - 1;
    b->used = 0;
    merge(b);
    if (b->prev && !b->prev->used) merge(b->prev);
}

void *calloc(size_t count, size_t size) {
    if (size && count > __d2_heap_size() / size) return exhausted();
    size *= count;
    void *p = malloc(size);
    if (p) memset(p, 0, size);
    return p;
}

void *realloc(void *ptr, size_t size) {
    if (!ptr) return malloc(size);
    if (!size) {
        free(ptr);
        return NULL;
    }
    Block *b = (Block *)ptr - 1;
    size_t need = padded(size);
    if (!need) return exhausted();
    if (need > b->size && b->next && !b->next->used &&
        need <= b->size + sizeof(Block) + b->next->size) merge(b);
    if (need <= b->size) {
        split(b, need);
        return ptr;
    }
    void *dst = malloc(size);
    if (dst) {
        memcpy(dst, ptr, b->size);
        free(ptr);
    }
    return dst;
}

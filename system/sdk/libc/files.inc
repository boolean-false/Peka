/* Имена принадлежат конкретному экземпляру VM. У ресурса и открытого файла разные сроки жизни */
enum { NODES = 48, HANDLES = 32, PATH_BYTES = 256 };
enum { MOUNT_BUFFER = 1, MOUNT_RESOURCE = 2 };
typedef struct {
    char path[PATH_BYTES];
    unsigned char *data;
    size_t size, capacity;
    unsigned refs;
    int mounted;
    unsigned resource;
} Node;

struct d2_file {
    Node *node;
    size_t pos;
    int flags, open, eof, error, disk;
    size_t extent;
    unsigned char *scan;
    char *buffer;
    size_t pending,read_begin,read_end;
};

static Node nodes[NODES];
static FILE handles[HANDLES] = {
    {.flags = O_RDONLY, .open = 1},
    {.flags = O_WRONLY, .open = 1},
    {.flags = O_WRONLY, .open = 1},
};
FILE *stdin = handles;
FILE *stdout = handles + 1;
FILE *stderr = handles + 2;

static int fail(int reason) {
    errno = reason;
    return -1;
}

#include "system.inc"

static FILE *handle(int fd) {
    if ((unsigned)fd < HANDLES && handles[fd].open) return handles + fd;
    errno = EBADF;
    return NULL;
}

static Node *lookup(const char *path, int create, int exclusive) {
    if (!path) {
        errno = EINVAL;
        return NULL;
    }
    while (path[0] == '.' && path[1] == '/') path += 2;
    if (!*path || strnlen(path, PATH_BYTES) == PATH_BYTES) {
        errno = *path ? ENAMETOOLONG : ENOENT;
        return NULL;
    }
    Node *slot = NULL;
    for (unsigned i = 0; i < NODES; ++i) {
        Node *node = nodes + i;
        if (!node->path[0]) {
            if (!node->refs && !slot) slot = node;
        } else if (strcmp(node->path, path) == 0) {
            if (!exclusive) return node;
            errno = EEXIST;
            return NULL;
        }
    }
    if (!create || !slot) {
        errno = create ? ENFILE : ENOENT;
        return NULL;
    }
    strcpy(slot->path, path);
    return slot;
}

static void release(Node *node) {
    if (!node->mounted) free(node->data);
    memset(node, 0, sizeof(*node));
}

int d2_mount(const char *path, const void *data, size_t size) {
    if ((!data && size) || size > INT_MAX) return fail(EINVAL);
    Node *node = lookup(path, 1, 1);
    if (!node) return -1;
    node->data = (unsigned char *)data;
    node->size = size;
    node->mounted = MOUNT_BUFFER;
    return 0;
}

int d2_mount_resource(const char *path, unsigned id) {
    int size = d2_sys(D2_RESOURCE_SIZE, (int)id);
    if (size < 0) return fail(ENOENT);
    Node *node = lookup(path, 1, 1);
    if (!node) return -1;
    node->resource = id;
    node->size = (size_t)size;
    node->mounted = MOUNT_RESOURCE;
    return 0;
}

int d2_unmount(const char *path) {
    Node *node = lookup(path, 0, 0);
    if (!node) return -1;
    if (!node->mounted) return fail(EINVAL);
    if (node->refs) return fail(EBUSY);
    release(node);
    return 0;
}

int open(const char *path, int flags, ...) {
    int mode = flags & O_ACCMODE;
    if (mode == O_ACCMODE || (mode == O_RDONLY && (flags & O_TRUNC))) return fail(EINVAL);
    int fd = 3;
    while (fd < HANDLES && handles[fd].open) ++fd;
    if (fd == HANDLES) return fail(EMFILE);
    if (hosted() && !lookup(path, 0, 0)) {
        int n=named(D2_OPEN,path,fd,flags);
        if (n<0) return -1;
        handles[fd]=(FILE){.flags=flags,.open=1,.disk=1,.extent=(size_t)n};
        return fd;
    }
    Node *node = lookup(path, flags & O_CREAT, (flags & O_CREAT) && (flags & O_EXCL));
    if (!node) return -1;
    if (node->mounted && mode != O_RDONLY) return fail(EACCES);
    if (flags & O_TRUNC) node->size = 0;
    ++node->refs;
    handles[fd] = (FILE){.node = node, .flags = flags, .open = 1};
    return fd;
}

static int drain(FILE *f) {
    if (!f->pending) return 0;
    int n=write((int)(f-handles),f->buffer,f->pending);
    if (n==(int)f->pending) { f->pending=0; return 0; }
    if (n>0) {
        f->pending-=n;
        memmove(f->buffer,f->buffer+n,f->pending);
    }
    f->error=1;
    return EOF;
}

int close(int fd) {
    FILE *f = handle(fd);
    if (!f) return -1;
    int result=drain(f);
    f->open = 0;
    if (f->scan) { free(f->scan); f->scan=NULL; }
    if (f->disk && remote(d2_request(D2_CLOSE,fd,0,0,NULL,0,0))<0) return -1;
    if (f->node && --f->node->refs == 0 && !f->node->path[0]) release(f->node);
    return result;
}

ssize_t read(int fd, void *dst, size_t size) {
    FILE *f = handle(fd);
    if (!f || (f->flags & O_ACCMODE) == O_WRONLY) return fail(EBADF);
    Node *node = f->node;
    if (f->pending && drain(f)) return -1;
    if (f->scan) {
        if (f->pos>=f->extent) return 0;
        if (size>f->extent-f->pos) size=f->extent-f->pos;
        if (size) memcpy(dst,f->scan+f->pos,size);
        f->pos+=size;
        return size;
    }
    if (f->disk || (fd==0 && hosted())) return remote_io(f,0,dst,size);
    if (!node || f->pos >= node->size || !size) return 0;
    if (size > node->size - f->pos) size = node->size - f->pos;
    if (node->mounted == MOUNT_RESOURCE) {
        size_t used = 0;
        while (used < size) {
            unsigned count = size - used;
            if (count > 65536) count = 65536;
            unsigned request[4] = {node->resource, f->pos, (uintptr_t)dst + used, count};
            int got = d2_sys(D2_RESOURCE_READ, (int)(uintptr_t)request);
            if (got != (int)count) return used ? (ssize_t)used : fail(EIO);
            used += count;
            f->pos += count;
        }
        return (ssize_t)used;
    }
    memcpy(dst, node->data + f->pos, size);
    f->pos += size;
    return (ssize_t)size;
}

ssize_t write(int fd, const void *src, size_t size) {
    FILE *f = handle(fd);
    if (!f || (f->flags & O_ACCMODE) == O_RDONLY) return fail(EBADF);
    if (size > INT_MAX) return fail(EOVERFLOW);
    if (!size) return 0;
    Node *node = f->node;
    if (f->scan) { free(f->scan); f->scan=NULL; }
    if (f->disk || (!node && hosted())) return remote_io(f,1,(void *)src,size);
    if (!node) {
        const unsigned char *p = src;
        for (size_t i = 0; i < size; ++i) d2_putc(p[i]);
        return (ssize_t)size;
    }
    size_t pos = f->flags & O_APPEND ? node->size : f->pos;
    if (size > INT_MAX - pos) return fail(EOVERFLOW);
    size_t end = pos + size;
    if (end > node->capacity) {
        size_t capacity = node->capacity ? 2 * node->capacity : 64;
        if (capacity < end) capacity = end;
        unsigned char *p = realloc(node->data, capacity);
        if (!p && capacity != end) {
            capacity = end;
            p = realloc(node->data, end);
        }
        if (!p) return fail(ENOSPC);
        node->data = p;
        node->capacity = capacity;
    }
    if (pos > node->size) memset(node->data + node->size, 0, pos - node->size);
    memcpy(node->data + pos, src, size);
    f->pos = end;
    if (end > node->size) node->size = end;
    return (ssize_t)size;
}

off_t lseek(int fd, off_t offset, int origin) {
    FILE *f = handle(fd);
    if (!f) return -1;
    if (f->pending && drain(f)) return -1;
    if (!f->node && !f->disk) return fail(EINVAL);
    size_t base;
    if (origin == SEEK_SET) base = 0;
    else if (origin == SEEK_CUR) base = f->pos;
    else if (origin == SEEK_END) base = f->disk?f->extent:f->node->size;
    else return fail(EINVAL);
    if ((offset < 0 && (0u - (unsigned)offset) > base) ||
        (offset > 0 && (unsigned)offset > INT_MAX - base)) return fail(EINVAL);
    f->pos = base + (unsigned)offset;
    return (off_t)f->pos;
}

int access(const char *path, int mode) {
    Node *node = lookup(path, 0, 0);
    if (!node && hosted()) return named(D2_ACCESS,path,0,mode);
    if (!node) return -1;
    if ((mode & X_OK) || (node->mounted && (mode & W_OK))) return fail(EACCES);
    return 0;
}

static int file_info(Node *node, struct stat *info) {
    if (!node) return -1;
    info->st_size = (off_t)node->size;
    info->st_mode = node->mounted ? 0444 : 0666;
    return 0;
}

int stat(const char *path, struct stat *info) {
    Node *node=lookup(path,0,0);
    if (!node && path && hosted()) return remote_stat(0,path,info);
    return file_info(node,info);
}

int fstat(int fd, struct stat *info) {
    FILE *f = handle(fd);
    if (f && f->disk) return remote_stat(fd,NULL,info);
    if (!f || !f->node) return fail(EBADF);
    return file_info(f->node, info);
}

int unlink(const char *path) {
    Node *node = lookup(path, 0, 0);
    if (!node && hosted()) return named(D2_UNLINK,path,0,0);
    if (!node) return -1;
    if (node->mounted) return fail(EACCES);
    node->path[0] = 0;
    if (!node->refs) release(node);
    return 0;
}

int remove(const char *path) { return unlink(path); }

int mkdir(const char *path, mode_t mode) {
    if (hosted()) return named(D2_MKDIR,path,0,mode);
    return fail(ENOSYS);
}

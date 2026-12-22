/* В активном процессе имена по умолчанию обрабатывает ядро его компьютера */
static int hosted(void) {
    static int active;
    if (!active) active=d2_sys(D2_CALL,-1)==1?1:-1;
    return active==1;
}

static int remote(int result) {
    return result<0?fail(-result):result;
}

static int named(unsigned op, const char *path, unsigned fd, unsigned flags) {
    if (!path) return fail(EINVAL);
    size_t n=strnlen(path,PATH_BYTES);
    if (n==PATH_BYTES) return fail(ENAMETOOLONG);
    return remote(d2_request(op,fd,0,flags,path,n+1,0));
}

static int remote_stat(int fd, const char *path, struct stat *info) {
    char buf[PATH_BYTES];
    size_t n=0;
    if (path) {
        n=strnlen(path,sizeof(buf));
        if (n==sizeof(buf)) return fail(ENAMETOOLONG);
        memcpy(buf,path,++n);
    }
    int r=d2_request(path?D2_STAT:D2_FSTAT,fd,0,0,buf,n,sizeof(*info));
    if (r<0) return remote(r);
    memcpy(info,buf,sizeof(*info));
    return 0;
}

static ssize_t remote_io(FILE *f, int output, void *data, size_t count) {
    unsigned used=0;
    unsigned fd=(unsigned)(f-handles);
    if (count>INT_MAX) return fail(EOVERFLOW);
    if (output && (f->flags&O_APPEND)) f->pos=f->extent;
    while (used<count) {
        unsigned n=count-used;
        if (n>D2_CALL_MAX) n=D2_CALL_MAX;
        int r=d2_request(output?D2_WRITE:D2_READ,fd,f->pos,0,(char *)data+used,output?n:0,output?0:n);
        if (r<0 || (unsigned)r>n) {
            fail(r<0?-r:EIO);
            return used?(ssize_t)used:-1;
        }
        used+=r;
        if (fd>=3) {
            f->pos+=r;
            if (output && f->pos>f->extent) f->extent=f->pos;
        }
        if ((unsigned)r<n) break;
    }
    return used;
}

int rename(const char *src, const char *dest) {
    if (!hosted()) return fail(ENOSYS);
    if (!src || !dest) return fail(EINVAL);
    size_t a=strnlen(src,PATH_BYTES), b=strnlen(dest,PATH_BYTES);
    if (a==PATH_BYTES || b==PATH_BYTES) return fail(ENAMETOOLONG);
    char path[PATH_BYTES*2];
    memcpy(path,src,a+1);
    memcpy(path+a+1,dest,b+1);
    return remote(d2_request(D2_RENAME,0,0,0,path,a+b+2,0));
}

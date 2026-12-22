/* По умолчанию вывод без буфера. При setbuf память принадлежит вызывающей программе */
FILE *fopen(const char *restrict path, const char *restrict mode) {
    int flags;
    if (*mode == 'r') flags = O_RDONLY;
    else if (*mode == 'w') flags = O_WRONLY | O_CREAT | O_TRUNC;
    else if (*mode == 'a') flags = O_WRONLY | O_CREAT | O_APPEND;
    else {
        errno = EINVAL;
        return NULL;
    }
    while (*++mode) {
        if (*mode == '+') flags = (flags & ~O_ACCMODE) | O_RDWR;
        else if (*mode == 'x' && (flags & O_CREAT)) flags |= O_EXCL;
        else if (*mode != 'b') {
            errno = EINVAL;
            return NULL;
        }
    }
    int fd = open(path, flags);
    if (fd < 0) return NULL;
    FILE *f = handles + fd;
    if ((flags & O_APPEND) && (flags & O_ACCMODE) != O_RDWR) f->pos = f->disk?f->extent:f->node->size;
    return f;
}

int fclose(FILE *stream) { return close((int)(stream - handles)); }
int feof(FILE *stream) { return stream->eof; }
int ferror(FILE *stream) { return stream->error; }
void clearerr(FILE *stream) { stream->error = stream->eof = 0; }
static int flush_output(void) {
    int result=0;
    for (int i=0;i<HANDLES;i++)
        if (handles[i].open && handles[i].pending && drain(handles+i)) result=EOF;
    return result;
}

void __d2_flush_output(void) { flush_output(); }

int fflush(FILE *stream) {
    if (stream && !stream->open) return fail(EBADF);
    if (!stream) {
        int result=flush_output();
        if (hosted() && remote(d2_request(D2_FLUSH,0,0,0,NULL,0,0))<0) return EOF;
        return result;
    }
    if (drain(stream)) return EOF;
    if (stream && stream->disk) return remote(d2_request(D2_FLUSH,stream-handles,0,0,NULL,0,0));
    return 0;
}
void setbuf(FILE *restrict stream, char *restrict buf) {
    if (!stream->open || drain(stream)) return;
    if ((stream->flags&O_ACCMODE)==O_RDONLY && !stream->disk) return;
    stream->read_begin=stream->read_end=0;
    stream->buffer=buf;
}

int fseek(FILE *stream, long offset, int origin) {
    if (lseek((int)(stream - handles), offset, origin) < 0) return -1;
    stream->eof = 0;
    return 0;
}

long ftell(FILE *stream) {
    return lseek((int)(stream - handles), 0, SEEK_CUR);
}

void rewind(FILE *stream) {
    fseek(stream, 0, SEEK_SET);
    clearerr(stream);
}

static size_t transfer(FILE *f, int output, void *data, size_t size, size_t n) {
    if (!size || !n) return 0;
    if (n > INT_MAX / size) {
        f->error = 1;
        errno = EOVERFLOW;
        return 0;
    }
    size_t bytes = size * n;
    int fd = (int)(f - handles);
    if (output && f->open && f->buffer && (f->flags&O_ACCMODE)!=O_RDONLY) {
        size_t used=0;
        while (used<bytes) {
            if (f->pending==BUFSIZ && drain(f)) break;
            size_t part=BUFSIZ-f->pending;
            if (part>bytes-used) part=bytes-used;
            memcpy(f->buffer+f->pending,(char *)data+used,part);
            f->pending+=part;
            used+=part;
        }
        return used/size;
    }
    int count = output ? write(fd, data, bytes) : read(fd, data, bytes);
    if (count < 0) {
        f->error = 1;
        return 0;
    }
    if (!output && (size_t)count < bytes) f->eof = 1;
    return (size_t)count / size;
}

size_t fread(void *restrict dst, size_t size, size_t n, FILE *restrict stream) {
    return transfer(stream, 0, dst, size, n);
}

size_t fwrite(const void *restrict src, size_t size, size_t n, FILE *restrict stream) {
    return transfer(stream, 1, (void *)src, size, n);
}

int fputc(int c, FILE *stream) {
    unsigned char byte = (unsigned char)c;
    return fwrite(&byte, 1, 1, stream) ? byte : EOF;
}

int putchar(int c) { return fputc(c, stdout); }

int fputs(const char *restrict s, FILE *restrict stream) {
    size_t len = strlen(s);
    return fwrite(s, 1, len, stream) == len ? 0 : EOF;
}

int puts(const char *s) {
    if (fputs(s, stdout) == EOF) return EOF;
    return putchar('\n');
}

int fgetc(FILE *stream) {
    if (stream->scan && stream->pos<stream->extent && !stream->pending)
        return stream->scan[stream->pos++];
    // Чтение строки с диска не должно требовать системного вызова для каждого символа
    if (stream->open && stream->disk && stream->buffer && (stream->flags&O_ACCMODE)==O_RDONLY) {
        size_t pos=stream->pos;
        if (pos<stream->read_begin || pos>=stream->read_end) {
            int n=remote_io(stream,0,stream->buffer,BUFSIZ);
            stream->pos=pos;
            if (n<0) { stream->error=1; return EOF; }
            if (!n) { stream->eof=1; return EOF; }
            stream->read_begin=pos;
            stream->read_end=pos+n;
        }
        stream->pos++;
        return (unsigned char)stream->buffer[pos-stream->read_begin];
    }
    unsigned char c;
    return fread(&c, 1, 1, stream) ? c : EOF;
}

int getchar(void) { return fgetc(stdin); }

char *fgets(char *restrict dst, int size, FILE *restrict stream) {
    if (size <= 0) return NULL;
    int i = 0;
    while (i < size - 1) {
        int c = fgetc(stream);
        if (c == EOF) {
            if (!i || ferror(stream)) return NULL;
            break;
        }
        dst[i++] = (char)c;
        if (c == '\n') break;
    }
    dst[i] = 0;
    return dst;
}

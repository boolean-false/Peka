#include "base.inc"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "d2.h"
#include <d2fs.h>
#include <d2_os.h>

/* У процесса нет доступа к переменным окружения хоста */
char *getenv(const char *key) {
    static char home[] = ".";
    static char values[4][256];
    static unsigned cursor;
    if (!key || !*key || strlen(key)>=256) return NULL;
    if (d2_sys(D2_CALL,-1)==1) {
        char *value=values[cursor++%4];
        strcpy(value,key);
        return d2_environment(value,0,0)<0?NULL:value;
    }
    return strcmp(key, "HOME") == 0 ? home : NULL;
}

#include "math.inc"
#include "heap.inc"
#include "files.inc"
#include "io.inc"
#include "format.inc"
#include "scan.inc"

int fscanf(FILE *restrict stream, const char *restrict format, ...) {
    if (!stream->open || (stream->flags & O_ACCMODE) == O_WRONLY) {
        stream->error = 1;
        return fail(EBADF);
    }
    if (stream->pending && drain(stream)) return EOF;
    Node *node = stream->node;
    if (stream->pos >= (stream->disk?stream->extent:node?node->size:0)) {
        stream->eof = 1;
        return EOF;
    }
    if (node && node->mounted == MOUNT_RESOURCE) {
        stream->error = 1;
        return fail(ENOSYS);
    }
    /* Формат может захватить несколько строк. Для fscanf нужен непрерывный диапазон */
    if (stream->disk && !stream->scan) {
        size_t pos=stream->pos;
        stream->scan=malloc(stream->extent);
        if (!stream->scan) { stream->error=1; return fail(ENOMEM); }
        stream->pos=0;
        int n=remote_io(stream,0,stream->scan,stream->extent);
        stream->pos=pos;
        if (n!=(int)stream->extent) {
            free(stream->scan);
            stream->scan=NULL;
            stream->error=1;
            return fail(EIO);
        }
    }
    Input in = {.data=stream->disk?stream->scan:node->data,
                .size=stream->disk?stream->extent:node->size,.pos=stream->pos};
    va_list args;
    va_start(args, format);
    int n = scan_input(&in, format, args);
    va_end(args);
    stream->pos = in.pos;
    if (in.eof) stream->eof = 1;
    return n;
}

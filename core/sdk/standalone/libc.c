/* В независимом профиле есть два выходных потока. Порт 1 принимает байт */
#include "base.inc"
#include "d2_vm.h"

struct d2_file { int error; };
static FILE output[2];
FILE *stdout=output, *stderr=output+1;

static int fail(int reason) { errno=reason; return -1; }
void __d2_flush_output(void) {}
char *getenv(const char *key) { (void)key; return NULL; }

int fputc(int c, FILE *stream) {
    if (d2_sys(1,(unsigned char)c)<0) {
        stream->error=1;
        return fail(EIO);
    }
    return (unsigned char)c;
}

size_t fwrite(const void *restrict data, size_t size, size_t n, FILE *restrict stream) {
    const unsigned char *p=data;
    if (!size) return 0;
    if (n>SIZE_MAX/size) { stream->error=1; fail(EOVERFLOW); return 0; }
    for (size_t i=0; i<size*n; i++)
        if (fputc(p[i],stream)==EOF) return i/size;
    return n;
}

int fflush(FILE *stream) { (void)stream; return 0; }
int ferror(FILE *stream) { return stream->error; }
void clearerr(FILE *stream) { stream->error=0; }
int putchar(int c) { return fputc(c,stdout); }
int fputs(const char *restrict s, FILE *restrict stream) {
    size_t n=strlen(s);
    return fwrite(s,1,n,stream)==n ? 0 : EOF;
}
int puts(const char *s) { return fputs(s,stdout)==EOF ? EOF : putchar('\n'); }

#include "math.inc"
#include "heap.inc"
#include "format.inc"
#include "scan.inc"

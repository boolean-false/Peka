#ifndef D2_STDIO_BASE_H
#define D2_STDIO_BASE_H

#include <stdarg.h>
#include <stddef.h>

typedef struct d2_file FILE;
extern FILE *stdout;
extern FILE *stderr;

#define EOF (-1)
#define BUFSIZ 1024

int printf(const char *restrict format, ...);
int fprintf(FILE *restrict stream, const char *restrict format, ...);
int sprintf(char *restrict dst, const char *restrict format, ...);
int snprintf(char *restrict dst, size_t size, const char *restrict format, ...);
int vprintf(const char *restrict format, va_list args);
int vfprintf(FILE *restrict stream, const char *restrict format, va_list args);
int vsprintf(char *restrict dst, const char *restrict format, va_list args);
int vsnprintf(char *restrict dst, size_t size, const char *restrict format, va_list args);
int sscanf(const char *restrict s, const char *restrict format, ...);
int fputc(int c, FILE *stream);
int putchar(int c);
int fputs(const char *restrict s, FILE *restrict stream);
int puts(const char *s);
size_t fwrite(const void *restrict src, size_t size, size_t n, FILE *restrict stream);
int ferror(FILE *stream);
void clearerr(FILE *stream);
int fflush(FILE *stream);

#define putc(c, stream) fputc((c), (stream))

#endif

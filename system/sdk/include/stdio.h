#ifndef D2_STDIO_H
#define D2_STDIO_H
#include <d2_stdio.h>

extern FILE *stdin;
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
int fscanf(FILE *restrict stream, const char *restrict format, ...);
int fgetc(FILE *stream);
int getchar(void);
char *fgets(char *restrict dst, int size, FILE *restrict stream);
FILE *fopen(const char *restrict path, const char *restrict mode);
int fclose(FILE *stream);
size_t fread(void *restrict dst, size_t size, size_t n, FILE *restrict stream);
int fseek(FILE *stream, long offset, int origin);
long ftell(FILE *stream);
void rewind(FILE *stream);
int feof(FILE *stream);
void setbuf(FILE *restrict stream, char *restrict buf);
int remove(const char *path);
int rename(const char *src, const char *dest);
#define getc(stream) fgetc(stream)

#endif

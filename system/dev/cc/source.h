#ifndef CC_SOURCE_H
#define CC_SOURCE_H
#include <stddef.h>

typedef struct {
    char *data;
    size_t size,cap,pos;
} Source;

double cc_number(const char *text,char **end,int base);
Source *cc_open(const char *file);
Source *cc_input(char *data, size_t n);
void cc_write(Source *s,const char *p,size_t n);
void cc_printf(Source *s,const char *format,...);
int cc_line(char **out,size_t *capacity,Source *s);
char *cc_copy(const char *s,size_t n);
char *cc_directory(const char *file);
const char *cc_basename(const char *file);
char *cc_path(const char *dir,const char *name);
#endif

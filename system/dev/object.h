#ifndef D2_OBJECT_H
#define D2_OBJECT_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>

enum { OBJ_CODE=1, OBJ_LOCAL=2, OBJ_SCREEN=4, OBJ_V3=8, OBJ_V4=16, OBJ_WEAK=32 };
#define SHORT_FIX 0x80000000u
#define MAX_FILE (4u*1024*1024)
typedef unsigned char Byte;
typedef struct { Byte *p; unsigned n,cap; } Buffer;
typedef struct { const char *path; Byte *p; unsigned len; } Input;
typedef struct {
    unsigned ram,stack;
    int kind,icon;
    const char *title,*map;
} Options;

void fail(const char *format,...);
int same_file(const char *a,const char *b);
void *zero(size_t bytes);
void reserve(Buffer *b,unsigned n);
void put(Buffer *b,const void *data,unsigned len);
void addstr(Buffer *b,const char *s);
void byte(Buffer *b,unsigned x);
void word(Buffer *b,unsigned x);
void number(Buffer *b,unsigned x);
void patch(Byte *p,unsigned n);
unsigned get32(const Byte *p);
void read_input(Input *in,const char *path);
void publish(const char *path,const void *data,unsigned bytes);
#ifdef D2_GUEST
int begin_output(const char *path);
int repack_output(const char *path);
void finish_output(const char *path);
#endif
int source_kind(const char *path);
void link_program(Input *files,int count,const char *out,Options *opt);
int driver(int argc,char **argv);
#endif

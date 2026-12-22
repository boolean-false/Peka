#ifndef PEKA_VIDEO_H
#define PEKA_VIDEO_H

#include "d2.h"

enum {
    D2_V_TEXT=1, D2_V_MODE, D2_V_FILL, D2_V_COPY, D2_V_UPLOAD,
    D2_V_SPRITE, D2_V_DRAW, D2_V_CURSOR, D2_V_SHOW, D2_V_INFO, D2_V_FRAME, D2_V_MONITOR,
    D2_V_FOCUS, D2_V_UNICODE, D2_V_POINTER, D2_V_CHARSET, D2_V_COLS=80, D2_V_ROWS=25, D2_V_OUTPUTS=2
};

typedef struct {
    unsigned size, version, op, output;
    int x,y;
    unsigned w,h,src,a,b,c;
} d2_video;

static inline int d2_graphics(d2_video *cmd) {
    cmd->size=sizeof(*cmd);
    cmd->version=1;
    return d2_sys(D2_GRAPHICS,(int)(__UINTPTR_TYPE__)cmd);
}

#define D2_ADDR(p) ((unsigned)(__UINTPTR_TYPE__)(p))

/* ПЗУ M1. Возвращает ширину 0, 1 или 2. Слева старший бит первой половины строки */
typedef struct { unsigned code; d2_u8 mask[16][2]; } d2_glyph;
static inline int d2_font(d2_glyph *g) { return d2_sys(D2_FONT,(int)D2_ADDR(g)); }

/* Знак Unicode либо номер в локальном шрифте. Цвет 0xRRGGBB либо номер в палитре */
typedef struct { unsigned symbol,mark,fg,bg; } d2_cell;
enum {
    D2_LOCAL=0x200000, D2_TRAIL=0x400000, D2_WIDE=0x800000,
    D2_INDEX=0x1000000, D2_BOLD=0x2000000, D2_UNDERLINE=0x4000000,
    D2_STRIKE=0x8000000, D2_DIM=0x10000000, D2_ITALIC=0x20000000
};
/* Соответствие местных знаков кодам Unicode при выводе в консоль хоста */
static inline int d2_charset(unsigned output,const unsigned *codes,unsigned count) {
    d2_video cmd={.op=D2_V_CHARSET,.output=output,.src=D2_ADDR(codes),.a=count};
    return d2_graphics(&cmd);
}

static inline int d2_text_grid(unsigned output,unsigned cols,unsigned rows,int unicode,const void *cells,
                               const void *font,unsigned count,const void *rgb,int x,int y) {
    d2_video cmd={0,0,unicode?D2_V_UNICODE:D2_V_TEXT,output,x,y,cols,rows,D2_ADDR(cells),D2_ADDR(font),D2_ADDR(rgb),count};
    return d2_graphics(&cmd);
}
static inline int d2_unicode_screen(unsigned output, const d2_cell *cells,
                                    const void *font, unsigned count, const void *rgb, int x, int y) {
    return d2_text_grid(output,80,25,1,cells,font,count,rgb,x,y);
}

/* 80x25. Младший байт ячейки - знак, старший - цвет фона и текста */
static inline int d2_text_screen(unsigned output, const unsigned short *cells,
                                 const void *font, unsigned count, const void *rgb, int x, int y) {
    return d2_text_grid(output,80,25,0,cells,font,count,rgb,x,y);
}

/* INFO возвращает разрешение w,h, число выходов в a, режимов в b и память спрайтов в c */
static inline int d2_mode_info(unsigned index,d2_video *cmd) {
    *cmd=(d2_video){.op=D2_V_INFO,.src=index};
    return d2_graphics(cmd);
}

static inline int d2_monitor_info(unsigned output,unsigned index,d2_video *cmd) {
    *cmd=(d2_video){.op=D2_V_MONITOR,.output=output,.src=index};
    return d2_graphics(cmd);
}

static inline int d2_video_focus(void) {
    d2_video cmd={.op=D2_V_FOCUS};
    return d2_graphics(&cmd);
}

static inline int d2_video_mode(unsigned output,unsigned w,unsigned h) {
    d2_video v={.op=D2_V_MODE,.output=output,.w=w,.h=h};
    return d2_graphics(&v);
}

static inline int d2_rect(unsigned output,int x,int y,unsigned w,unsigned h,unsigned rgba) {
    d2_video v={0,0,D2_V_FILL,output,x,y,w,h,rgba,0,0,0};
    return d2_graphics(&v);
}

static inline int d2_copy_rect(unsigned output,int x,int y,unsigned w,unsigned h,unsigned sx,unsigned sy) {
    d2_video v={0,0,D2_V_COPY,output,x,y,w,h,0,sx,sy,0};
    return d2_graphics(&v);
}

static inline int d2_upload(unsigned output,int x,int y,unsigned w,unsigned h,const void *rgba,unsigned pitch) {
    d2_video v={0,0,D2_V_UPLOAD,output,x,y,w,h,D2_ADDR(rgba),pitch,0,0};
    return d2_graphics(&v);
}

/* Общий набор спрайтов для двух выходов. Нулевые размеры освобождают слот */
static inline int d2_sprite(unsigned slot,unsigned w,unsigned h,const void *rgba) {
    d2_video v={.op=D2_V_SPRITE,.w=w,.h=h,.src=D2_ADDR(rgba),.a=slot};
    return d2_graphics(&v);
}

static inline int d2_draw(unsigned output,int x,int y,unsigned slot,unsigned opacity) {
    d2_video v={.op=D2_V_DRAW,.output=output,.x=x,.y=y,.src=slot,.a=opacity};
    return d2_graphics(&v);
}

static inline int d2_cursor(unsigned output,int x,int y,int slot,unsigned hot_x,unsigned hot_y) {
    d2_video v={.op=D2_V_CURSOR,.output=output,.x=x,.y=y,.src=(unsigned)slot,.a=hot_x,.b=hot_y};
    return d2_graphics(&v);
}

/* Указатель следует за мышью без публикации нового кадра. Слот -1 скрывает его */
static inline int d2_pointer_sprite(int slot,unsigned hot_x,unsigned hot_y) {
    d2_video v={.op=D2_V_POINTER,.src=(unsigned)slot,.a=hot_x,.b=hot_y};
    return d2_graphics(&v);
}

static inline int d2_show(unsigned output) {
    d2_video v={.op=D2_V_SHOW,.output=output};
    return d2_graphics(&v);
}

static inline int d2_output_frame(unsigned output,unsigned w,unsigned h,unsigned format,
                                  const void *pixels,const void *palette) {
    unsigned frame[8]={32,1,w,h,format,D2_ADDR(pixels),D2_ADDR(palette),0};
    d2_video v={.op=D2_V_FRAME,.output=output,.src=D2_ADDR(frame)};
    return d2_graphics(&v);
}

#endif

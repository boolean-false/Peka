#ifndef PEK_TTY_H
#define PEK_TTY_H
#include "system.h"

/* Одна текущая строка. Хозяин решает, выдать следующую из кольца или сдвинуть экран */
typedef struct {
    d2_cell *line;
    d2_cell *(*advance)(int wrapped);
    int width,x,end;
    unsigned fg,bg,style;
    int state,n,params[24];
    unsigned pending,least;
    int more;
} Terminal;

void term_begin(Terminal *t,int width,d2_cell *line,d2_cell *(*advance)(int));
void term_write(Terminal *t,const char *s,unsigned size,int fg,int bg);
void term_reset(Terminal *t);
void term_next(Terminal *t);
void term_put(d2_cell *line,int x,int width,unsigned ch,int n,unsigned fg,unsigned bg);
#endif

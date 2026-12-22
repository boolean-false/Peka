/* Один поток UTF-8 и ANSI для консоли и окна. Границы записей произвольны */
#include "tty.h"

enum { TEXT, ESC, CSI, SKIP_CSI, STRING, STRING_ESC, CHARSET };
enum { REVERSE=1, CONCEAL=2, DEFAULT_COLOR=0xffffffffu };

static void reset_style(Terminal *t) {
    t->fg=t->bg=DEFAULT_COLOR;
    t->style=0;
}

void term_reset(Terminal *t) {
    reset_style(t);
    t->state=TEXT;
    t->more=0;
}

void term_begin(Terminal *t,int width,d2_cell *line,d2_cell *(*advance)(int)) {
    t->x=t->end=0;
    t->width=width;
    t->line=line;
    t->advance=advance;
    term_reset(t);
}

static void next_row(Terminal *t,int wrapped) {
    t->line=t->advance(wrapped);
    t->x=t->end=0;
}

void term_next(Terminal *t) { next_row(t,0); }

static unsigned cube(int n) { return n?55+n*40:0; }

static unsigned ansi(int n) {
    static const unsigned normal[]={
        0x101718,0xdb4840,0x44b578,0xd7ac50,0x669ce3,0xb67ad7,0x46bdbd,0xcacfc7,
        0x7f9193,0xff796d,0x90df9e,0xffdf8c,0x93bdff,0xd6a2ff,0x7ee4e6,0xfffaf0
    };
    if (n<16) return normal[n];
    if (n>=232) return (8+10*(n-232))*0x10101u;
    n-=16;
    return (cube(n/36)<<16)|(cube(n/6%6)<<8)|cube(n%6);
}

static void sgr(Terminal *t) {
    int *p=t->params;
    for (int i=0;i<=t->n;i++) {
        int n=p[i];
        if (!n) reset_style(t);
        else if (n==1) t->style|=D2_BOLD;
        else if (n==2) t->style|=D2_DIM;
        else if (n==3) t->style|=D2_ITALIC;
        else if (n==4) t->style|=D2_UNDERLINE;
        else if (n==7) t->style|=REVERSE;
        else if (n==8) t->style|=CONCEAL;
        else if (n==9) t->style|=D2_STRIKE;
        else if (n==22) t->style&=~(D2_BOLD|D2_DIM);
        else if (n==23) t->style&=~D2_ITALIC;
        else if (n==24) t->style&=~D2_UNDERLINE;
        else if (n==27) t->style&=~REVERSE;
        else if (n==28) t->style&=~CONCEAL;
        else if (n==29) t->style&=~D2_STRIKE;
        else if (n>=30 && n<38) t->fg=ansi(n-30);
        else if (n>=90 && n<98) t->fg=ansi(n-90+8);
        else if (n>=40 && n<48) t->bg=ansi(n-40);
        else if (n>=100 && n<108) t->bg=ansi(n-100+8);
        else if (n==39) t->fg=DEFAULT_COLOR;
        else if (n==49) t->bg=DEFAULT_COLOR;
        else if (n==38 || n==48) {
            unsigned color;
            if (i+2<=t->n && p[i+1]==5) {
                i+=2;
                if (p[i]>255) continue;
                color=ansi(p[i]);
            } else if (i+4<=t->n && p[i+1]==2) {
                i+=4;
                if ((p[i-2]|p[i-1]|p[i])>255) continue;
                color=(p[i-2]<<16)|(p[i-1]<<8)|p[i];
            } else return;
            if (n==38) t->fg=color;
            else t->bg=color;
        }
    }
}

/* При перезаписи любой части широкого знака убираем и вторую половину */
void term_put(d2_cell *line,int x,int width,unsigned ch,int n,unsigned fg,unsigned bg) {
    if (!n) {
        if (!x || x>width) return;
        int i=x-1;
        if ((line[i].symbol&D2_TRAIL) && i) i--;
        if (ch==0x200c || ch==0x200d || (ch>=0xfe00 && ch<=0xfe0f) || ch>=0xe0000) return;
        line[i].mark=ch;
        if (line[i].symbol&D2_WIDE && i+1<width) line[i+1].mark=ch;
        return;
    }
    if (x<0 || x+n>width) return;
    d2_cell blank={D2_LOCAL,0,fg,bg};
    if (x && (line[x].symbol&D2_TRAIL)) line[x-1]=blank;
    if (x+n<width && (line[x+n].symbol&D2_TRAIL)) line[x+n]=blank;
    int g=local_glyph(ch);
    unsigned id=g>=0?D2_LOCAL|g:ch;
    if (n==2) id|=D2_WIDE;
    line[x]=(d2_cell){id,0,fg,bg};
    if (n==2) line[x+1]=(d2_cell){id|D2_TRAIL,0,fg,bg};
}

static void put(Terminal *t,unsigned ch,int ink,int paper) {
    int n=cell_width(ch);
    if (n && t->x+n>t->width) next_row(t,1);
    unsigned fg=t->fg==DEFAULT_COLOR?(unsigned)(D2_INDEX|ink):t->fg;
    unsigned bg=t->bg==DEFAULT_COLOR?(unsigned)(D2_INDEX|paper):t->bg;
    if (t->style&REVERSE) { unsigned tmp=fg; fg=bg; bg=tmp; }
    if (t->style&CONCEAL) fg=bg;
    term_put(t->line,t->x,t->width,ch,n,fg|(t->style&~3u),bg);
    t->x+=n;
    if (t->x>t->end) t->end=t->x;
}

static void csi(Terminal *t,int command,int fg,int bg) {
    int n=t->params[0],step=n?n:1;
    if (command=='m') sgr(t);
    else if (command=='K' && n<=2) {
        int start=n==0?t->x:0,limit=n==1?t->x+1:t->width;
        int old=t->x;
        t->x=start;
        while (t->x<limit && t->x<t->width) put(t,' ',fg,bg);
        t->x=old;
    } else if (command=='C' || command=='D' || command=='G') {
        int x=command=='G'?step-1:t->x+(command=='C'?step:-step);
        t->x=x<0?0:x>=t->width?t->width-1:x;
    }
}

/* Строковые команды терминала не передаём за пределы гостя. Память под их текст не выделяется */
static void control(Terminal *t,int c,int fg,int bg) {
    if (c==24 || c==26) { t->state=TEXT; return; }
    if (t->state==STRING || t->state==STRING_ESC) {
        if (c==7 || (t->state==STRING_ESC && c=='\\')) t->state=TEXT;
        else t->state=c==27?STRING_ESC:STRING;
    } else if (c==27) t->state=ESC;
    else if (t->state==ESC) {
        if (c=='[') { t->n=t->params[0]=0; t->state=CSI; }
        else if (c==']' || c=='P' || c=='_' || c=='^' || c=='X') t->state=STRING;
        else t->state=c>=0x20 && c<=0x2f?CHARSET:TEXT;
    } else if (t->state==CHARSET) t->state=TEXT;
    else if (c>=64 && c<=126) {
        if (t->state==CSI) csi(t,c,fg,bg);
        t->state=TEXT;
    } else if (t->state==CSI) {
        if (c>='0' && c<='9' && t->params[t->n]<10000)
            t->params[t->n]=t->params[t->n]*10+c-'0';
        else if (c==';' && t->n+1<(int)(sizeof(t->params)/sizeof(*t->params))) t->params[++t->n]=0;
        else t->state=SKIP_CSI;
    }
}

void term_write(Terminal *t,const char *s,unsigned size,int fg,int bg) {
    for (unsigned i=0;i<size;i++) {
        unsigned c=(unsigned char)s[i];
        if (t->more) {
            if ((c&192)==128) {
                t->pending=t->pending*64+(c&63);
                if (--t->more) continue;
                c=t->pending;
                if (c<t->least || (c>=0xd800 && c<=0xdfff) || c>0x10ffff) c=0xfffd;
                if (c>0x9f) put(t,c,fg,bg);
                continue;
            }
            t->more=0;
            put(t,0xfffd,fg,bg);
        }
        if (t->state!=TEXT || c==27) control(t,c,fg,bg);
        else if (c=='\n') term_next(t);
        else if (c=='\r') t->x=0;
        else if (c=='\b' && t->x) t->x--;
        else if (c=='\t') {
            int n=8-t->x%8;
            while (n--) put(t,' ',fg,bg);
        } else if (c>=32 && c<127) put(t,c,fg,bg);
        else if (c>=194 && c<=244) {
            t->more=c<224?1:c<240?2:3;
            t->pending=c&(63>>t->more);
            t->least=c<224?128:c<240?2048:65536;
        } else if (c>127) put(t,0xfffd,fg,bg);
    }
}

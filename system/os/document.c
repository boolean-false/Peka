#include "system.h"
#include <d2_document.h>

static void index_text(Document *d) {
    d->lines=1;
    d->first[0]=0;
    for (int i=0;i<d->len;i++) if (d->text[i]=='\n') d->first[d->lines++]=i+1;
    d->first[d->lines]=d->len+1;
}

void doc_init(Document *d,const char *src,int size) {
    d->caret=d->len=d->top=d->left=d->number=d->column=d->dirty=0;
    for (int i=0;i<size;i++) if (src[i]!='\r') d->text[d->len++]=src[i];
    d->text[d->len]=0;
    index_text(d);
}

int doc_position(const Document *d,int line,int column) {
    if (line>=d->lines) return d->len;
    if (line<0) return 0;
    return d->first[line]+cell_offset(d->text+d->first[line],column);
}

void doc_scroll(Document *d,int width,int height) {
    int line=0,limit=d->lines;
    while (limit-line>1) {
        int mid=(line+limit)/2;
        if (d->first[mid]<=d->caret) line=mid;
        else limit=mid;
    }
    d->number=line;
    d->column=0;
    const char *p=d->text+d->first[line];
    while (p<d->text+d->caret) d->column+=cell_width(utf8_get(&p));
    if (line<d->top) d->top=line;
    if (line>=d->top+height) d->top=line-height+1;
    if (d->column<d->left) d->left=d->column;
    if (d->column>=d->left+width) {
        d->left=d->column-width+1;
        const char *line_start=d->text+d->first[line],*s=line_start;
        int n=0;
        while (n<d->left && s<p) n+=cell_width(utf8_get(&s));
        d->left=n;
    }
}

int doc_key(Document *d,int k,int height) {
    int at=d->caret;
    char *text=d->text;
    if (k==D2_HOME) d->caret=d->first[d->number];
    else if (k==D2_END) d->caret=d->first[d->number+1]-1;
    else if ((k==D2_LEFT_ARROW || k==8) && at>0) {
        do { d->caret--; } while (d->caret && (text[d->caret]&192)==128);
        if (k==8) {
            memmove(text+d->caret,text+at,d->len-at+1);
            d->len-=at-d->caret;
            d->dirty=1;
            index_text(d);
        }
    } else if ((k==D2_RIGHT_ARROW || k==D2_DELETE) && at<d->len) {
        int end=at;
        do { end++; } while (end<d->len && (text[end]&192)==128);
        if (k==D2_RIGHT_ARROW) d->caret=end;
        else {
            memmove(text+at,text+end,d->len-end+1);
            d->len-=end-at;
            d->dirty=1;
            index_text(d);
        }
    } else if (k==D2_UP_ARROW || k==D2_DOWN_ARROW || k==D2_PAGE_UP || k==D2_PAGE_DOWN) {
        int y=d->number+(k==D2_UP_ARROW?-1:k==D2_DOWN_ARROW?1:k==D2_PAGE_UP?-height:height);
        d->caret=doc_position(d,y<0?0:y>=d->lines?d->lines-1:y,d->column);
    } else if (k==13 || k==9 || (k>=32 && k<=0x10ffff)) {
        char bytes[4]={' ',' ',' ',' '};
        int n=k==9?4:utf8_put(bytes,k==13?'\n':k);
        if (d->len+n>D2_CALL_MAX) return FS_LONG;
        memmove(text+at+n,text+at,d->len-at+1);
        memcpy(text+at,bytes,n);
        d->len+=n;
        d->caret+=n;
        d->dirty=1;
        index_text(d);
    }
    return 0;
}

#ifndef D2_DOCUMENT_H
#define D2_DOCUMENT_H
#include <d2_os.h>

int utf8_get(const char **src);
int utf8_put(char *dst,unsigned ch);
const char *problem(int error);

/* Буфер обоих редакторов. Позиции храним в байтах UTF-8, столбцы считаем в символах */
typedef struct {
    char text[D2_CALL_MAX+1];
    unsigned short first[D2_CALL_MAX+2];
    int len,caret,top,left,number,column,lines,dirty;
} Document;

void doc_init(Document *d,const char *src,int size);
int doc_position(const Document *d,int line,int column);
void doc_scroll(Document *d,int width,int height);
int doc_key(Document *d,int k,int height);
#endif

#ifndef PEK_JSON_H
#define PEK_JSON_H
/* Чтение JSON на месте. Строки ссылаются на изменяемый входной буфер.
   У каждой записи after указывает за всё поддерево, в том числе у вложенных массивов */
#include <string.h>

typedef struct pek_json {
    const char *text;
    struct pek_json *after;
    int type;
} pek_json;

typedef struct {
    char *cursor;
    pek_json *next,*end;
} pek_reader;

static inline void pek_spaces(pek_reader *r) {
    char *p=r->cursor;
    while (*p==' ' || *p=='\r' || *p=='\n' || *p=='\t') p++;
    r->cursor=p;
}

static inline int pek_hex(char **at) {
    int code=0;
    for (int i=0;i<4;i++) {
        int c=**at;
        if (c>='0' && c<='9') c-='0';
        else if (c>='a' && c<='f') c=c-'a'+10;
        else if (c>='A' && c<='F') c=c-'A'+10;
        else return -1;
        code=code*16+c;
        (*at)++;
    }
    return code;
}

/* Число байтов после первого. Ноль означает неверную последовательность */
static inline int pek_utf8_tail(unsigned c,const char *p) {
    unsigned d=(unsigned char)*p;
    if (c<194 || c>244 || (c==224 && d<160) || (c==237 && d>=160) ||
        (c==240 && d<144) || (c==244 && d>=144)) return 0;
    int n=c<224?1:c<240?2:3;
    for (int i=0;i<n;i++) if (((unsigned char)p[i]&192)!=128) return 0;
    return n;
}

static inline int pek_string(pek_reader *r,pek_json *v) {
    char *p=r->cursor+1,*out=p;
    v->text=out;
    while (*p!='"') {
        int c=(unsigned char)*p;
        if (c<32) return 0;
        p++;
        if (c=='\\') {
            c=*p;
            if (!c) return 0;
            p++;
            if (c=='u') {
                c=pek_hex(&p);
                if (c<0) return 0;
                if (c>=0xd800 && c<0xdc00) {
                    if (p[0]!='\\' || p[1]!='u') return 0;
                    p+=2;
                    int low=pek_hex(&p);
                    if (low<0xdc00 || low>=0xe000) return 0;
                    c=65536+1024*(c-0xd800)+low-0xdc00;
                } else if (c>=0xdc00 && c<0xe000) return 0;
            } else if (c=='n') c='\n';
            else if (c=='r') c='\r';
            else if (c=='t') c='\t';
            else if (c=='f') c='\f';
            else if (c=='b') c='\b';
            else if (c!='"' && c!='\\' && c!='/') return 0;
            /* Нулевой символ нельзя представить внутри строки C */
            if (!c) c=0xfffd;
            int len=c<128?1:c<2048?2:c<65536?3:4;
            for (int i=len-1;i>0;i--) { out[i]=128+(c&63); c>>=6; }
            out[0]=(len==1?0:len==2?192:len==3?224:240)+c;
            out+=len;
        } else {
            *out++=c;
            if (c>=128) {
                int more=pek_utf8_tail(c,p);
                if (!more) return 0;
                while (more--) *out++=*p++;
            }
        }
    }
    *out=0;
    r->cursor=p+1;
    return 1;
}

static inline int pek_digits(char **p) {
    if (**p<'0' || **p>'9') return 0;
    while (**p>='0' && **p<='9') (*p)++;
    return 1;
}

static inline int pek_value(pek_reader *r,int depth) {
    if (depth>24 || r->next==r->end) return 0;
    pek_spaces(r);
    pek_json *v=r->next++;
    char *p=r->cursor;
    v->text=p;
    v->type=*p;
    if (*p=='"') {
        if (!pek_string(r,v)) return 0;
    } else if (*p=='[' || *p=='{') {
        int object=*p=='{',close=object?'}':']';
        r->cursor++;
        pek_spaces(r);
        if (*r->cursor!=close) for (;;) {
            if (object) {
                if (*r->cursor!='"' || !pek_value(r,depth+1)) return 0;
                pek_spaces(r);
                if (*r->cursor!=':') return 0;
                r->cursor++;
            }
            if (!pek_value(r,depth+1)) return 0;
            pek_spaces(r);
            if (*r->cursor!=',') break;
            r->cursor++;
            pek_spaces(r);
        }
        if (*r->cursor!=close) return 0;
        r->cursor++;
    } else if (!strncmp(p,"true",4) || !strncmp(p,"null",4)) r->cursor+=4;
    else if (!strncmp(p,"false",5)) r->cursor+=5;
    else {
        if (*p=='-') p++;
        if (*p=='0') p++;
        else if (!pek_digits(&p)) return 0;
        if (*p=='.') { p++; if (!pek_digits(&p)) return 0; }
        if (*p=='e' || *p=='E') {
            p++;
            if (*p=='+' || *p=='-') p++;
            if (!pek_digits(&p)) return 0;
        }
        v->type='#';
        r->cursor=p;
    }
    v->after=r->next;
    return 1;
}

/* Результат - число занятых записей. Буфер должен заканчиваться нулём */
static inline int pek_parse(char *text,pek_json *nodes,unsigned capacity) {
    pek_reader reader={text,nodes,nodes+capacity};
    if (!pek_value(&reader,0)) return 0;
    pek_spaces(&reader);
    return *reader.cursor?0:(int)(reader.next-nodes);
}

static inline const pek_json *pek_get(const pek_json *obj,const char *key) {
    if (obj && obj->type=='{')
        for (const pek_json *k=obj+1;k<obj->after;k=(k+1)->after)
            if (!strcmp(k->text,key)) return k+1;
    return NULL;
}

static inline const char *pek_text(const pek_json *obj,const char *key) {
    const pek_json *v=pek_get(obj,key);
    return v && v->type=='"'?v->text:"";
}

/* Для размеров и счётчиков. Отрицательные и дробные значения не подходят */
static inline unsigned pek_count(const pek_json *obj,const char *key) {
    const pek_json *v=pek_get(obj,key);
    if (!v || v->type!='#') return 0;
    const char *s=v->text;
    unsigned n=0;
    while (*s>='0' && *s<='9') {
        unsigned digit=*s++-'0';
        if (n>(~0u-digit)/10) return ~0u;
        n=n*10+digit;
    }
    return *s=='.' || *s=='e' || *s=='E'?0:n;
}
#endif

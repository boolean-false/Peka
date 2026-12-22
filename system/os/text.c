#include "system.h"

int utf8_get(const char **src) {
    unsigned c=(unsigned char)*(*src)++;
    if (c<128) return c;
    if (c<194 || c>244) return 0xfffd;
    int n=c<224?1:c<240?2:3;
    c&=63>>n;
    for (int i=0;i<n;i++) {
        unsigned b=(unsigned char)**src;
        if ((b&192)!=128) return 0xfffd;
        (*src)++;
        c=c*64+(b&63);
    }
    if (c<(n==1?128:n==2?2048:65536) || (c>=0xd800 && c<=0xdfff) || c>0x10ffff) return 0xfffd;
    return c;
}

int utf8_put(char *dst, unsigned ch) {
    if ((ch>=0xd800 && ch<=0xdfff) || ch>0x10ffff) ch=0xfffd;
    if (ch<128) { *dst=ch; return 1; }
    int n=ch<2048?2:ch<65536?3:4;
    for (int i=n-1;i>0;i--) { dst[i]=128+(ch&63); ch>>=6; }
    *dst=(n==2?192:n==3?224:240)+ch;
    return n;
}

int local_glyph(unsigned c) {
    if (c>=32 && c<127) return c-32;
    if (c>=0x410 && c<=0x44f) return 95+c-0x410;
    if (c==0x401 || c==0x451) return c==0x401?159:160;
    if (c>=0x2190 && c<=0x2193) return 161+c-0x2190;
    return -1;
}

/* У процесса только последние запрошенные маски. Основной шрифт живёт в ПЗУ M1 */
const d2_glyph *lookup_glyph(unsigned ch,int *width) {
    static d2_glyph cache[128];
    static unsigned char columns[128];
    int i=(ch^(ch>>7))&127;
    d2_glyph *g=cache+i;
    if (g->code!=ch) {
        g->code=ch;
        int n=d2_font(g);
        if (n<0) {
            g->code=0xfffd;
            n=d2_font(g);
            if (n<0) { memset(g->mask,0,sizeof(g->mask)); n=1; }
        }
        columns[i]=n;
    }
    if (width) *width=columns[i];
    return g;
}

int cell_width(unsigned ch) {
    if (ch<128 || (ch>=0x400 && ch<0x480)) return 1;
    int n;
    lookup_glyph(ch,&n);
    return n;
}

int cell_offset(const char *text,int columns) {
    const char *s=text;
    while (*s && *s!='\n') {
        const char *start=s;
        columns-=cell_width(utf8_get(&s));
        if (columns<0) return start-text;
    }
    return s-text;
}

unsigned cells_in(const char *src) {
    unsigned n=0;
    while (*src) n+=cell_width(utf8_get(&src));
    return n;
}

#include "packed.h"

/* Дополнительные страницы каталога D2FS пишутся в конце тома */
static unsigned package_sectors(unsigned data) {
    unsigned reserve=FS_FIRST+2*(FS_PAGES-1)*(FS_CHUNK/512);
    return data>FS_LIMIT-reserve?FS_LIMIT:data+reserve;
}

static unsigned char *extension(unsigned char *out,unsigned n) {
    while (n>=255) { *out++=255; n-=255; }
    *out++=n;
    return out;
}

static unsigned packed_encode(const unsigned char *s,unsigned size,unsigned char *dst) {
    int last[16384];
    memset(last,-1,sizeof(last));
    unsigned char *out=dst;
    unsigned start=0,i=0;
    while (i+12<=size) {
        unsigned key;
        memcpy(&key,s+i,4);
        unsigned h=(key*2654435761u)>>18;
        int prior=last[h];
        last[h]=i;
        if (prior<0 || memcmp(s+i,s+prior,4)) { i++; continue; }
        unsigned n=4,literal=i-start;
        while (i+n<size-5 && s[prior+n]==s[i+n]) n++;
        *out++=((literal<15?literal:15)<<4)|(n<19?n-4:15);
        if (literal>=15) out=extension(out,literal-15);
        memcpy(out,s+start,literal);
        out+=literal;
        *out++=(unsigned char)(i-prior);
        *out++=(i-prior)>>8;
        if (n>=19) out=extension(out,n-19);
        i+=n;
        start=i;
    }
    unsigned tail=size-start;
    *out++=(tail<15?tail:15)<<4;
    if (tail>=15) out=extension(out,tail-15);
    memcpy(out,s+start,tail);
    return (unsigned)(out-dst)+tail;
}

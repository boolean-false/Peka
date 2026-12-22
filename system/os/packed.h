#ifndef PEK_PACKED_H
#define PEK_PACKED_H

/* PKZ1: длина D2FS, затем для каждого блока LZ4 конец в байтах и Adler-32.
   Блок без выигрыша хранится как есть. Все числа little-endian. */
enum { PK_MAGIC=0x315a4b50, PK_BLOCK=32768, PK_MAX=128*1024*1024 };
typedef struct { unsigned end, check; } PackedEntry;
typedef struct {
    unsigned magic, bytes;
    PackedEntry entry[PK_MAX/PK_BLOCK];
} PackedIndex;

static inline unsigned packed_count(unsigned bytes) {
    return (bytes+PK_BLOCK-1)/PK_BLOCK;
}

static inline unsigned packed_start(const PackedIndex *p,unsigned i) {
    return i?p->entry[i-1].end:8+packed_count(p->bytes)*8;
}

static inline int packed_valid(const PackedIndex *p,unsigned size) {
    if (p->magic!=PK_MAGIC || p->bytes<FS_FIRST*512 || p->bytes>PK_MAX || p->bytes%512) return 0;
    unsigned n=packed_count(p->bytes);
    for (unsigned i=0;i<n;i++) {
        unsigned pos=packed_start(p,i),end=p->entry[i].end;
        if (end<=pos || end>size || end-pos>PK_BLOCK) return 0;
    }
    return (p->entry[n-1].end+511)/512*512==size;
}

static inline unsigned packed_sum(const unsigned char *data,unsigned n) {
    unsigned a=1,b=0;
    while (n) {
        unsigned k=n>5552?5552:n;
        n-=k;
        while (k--) { a+=*data++; b+=a; }
        a%=65521;
        b%=65521;
    }
    return a+(b<<16);
}

static inline int packed_decode(unsigned char *dst,unsigned length,const unsigned char *src,unsigned size,unsigned check) {
    unsigned in=0,out=0;
    if (size==length) memcpy(dst,src,length);
    else {
        while (in<size) {
            unsigned token=src[in++],lit=token>>4,match=(token&15)+4;
            if (lit==15) {
                unsigned k;
                do { if (in==size) return 0; k=src[in++]; lit+=k; } while (k==255);
            }
            if (lit>size-in || lit>length-out) return 0;
            memcpy(dst+out,src+in,lit);
            in+=lit;
            out+=lit;
            if (in==size) break;
            if (size-in<2) return 0;
            unsigned offset=src[in]+256*src[in+1];
            in+=2;
            if (!offset || offset>out) return 0;
            if (match==19) {
                unsigned k;
                do { if (in==size) return 0; k=src[in++]; match+=k; } while (k==255);
            }
            if (match>length-out) return 0;
            while (match) {
                unsigned n=match<offset?match:offset;
                memcpy(dst+out,dst+out-offset,n);
                out+=n;
                match-=n;
                offset*=2;
            }
        }
        if (out!=length) return 0;
    }
    return packed_sum(dst,length)==check;
}
#endif

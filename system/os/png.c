/* Поток PNG читается до IEND. В памяти только окно DEFLATE, две строки и результат */
#include "picture.h"
#include <d2_document.h>

typedef unsigned char Byte;
enum { LOOK_BITS=9, LOOK_SIZE=1<<LOOK_BITS, WINDOW_SIZE=32768 };
typedef struct {
    int count[16],symbol[288],limit;
    unsigned short prefix[LOOK_SIZE];
} Codes;

typedef struct {
    FILE *f;
    Byte block[4096],dict[WINDOW_SIZE],rgb[768],alpha[256];
    Byte *row,*prev,*out;
    unsigned checksum,crc[256],bits,sum,adler;
    int pos,end,left,nbits,bad,produced,expected;
    int type,depth,colors,channels,step,stride,line,x,y,filter;
    int transparent,key[3];
    desk_region r;
    Codes literals,distances;
} Reader;

const char *picture_error(int rc) {
    if (rc==PNG_FORMAT) return "Не поддерживается этот формат PNG";
    if (rc==PNG_DAMAGED) return "Файл PNG повреждён";
    if (rc==PNG_SIZE) return "Слишком большой рисунок PNG";
    if (rc==-22) return "Нужен несжатый BMP на 8, 24 или 32 бита";
    return problem(rc);
}

static unsigned number(const Byte *b) {
    return ((unsigned)b[0]<<24) | (b[1]<<16) | (b[2]<<8) | b[3];
}

static void checksum(Reader *p,const Byte *s,int n) {
    unsigned c=p->checksum;
    for (int i=0;i<n;i++) c=p->crc[(c^s[i])&255]^(c>>8);
    p->checksum=c;
}

static int start_chunk(Reader *p,char *type) {
    Byte h[8];
    if (fread(h,1,8,p->f)!=8 || number(h)>16777216) return 0;
    p->left=number(h);
    memcpy(type,h+4,4);
    type[4]=0;
    for (int i=0;i<4;i++) {
        int c=type[i]|32;
        if (c<'a' || c>'z') return 0;
    }
    p->checksum=~0u;
    checksum(p,h+4,4);
    return 1;
}

static int read_part(Reader *p,Byte *dst,int n) {
    if (n>p->left || fread(dst,1,n,p->f)!=(unsigned)n) return 0;
    checksum(p,dst,n);
    p->left-=n;
    return 1;
}

static int end_chunk(Reader *p) {
    Byte c[4];
    return !p->left && fread(c,1,4,p->f)==4 && number(c)==~p->checksum;
}

/* Любая граница между IDAT может оказаться посередине кода */
static int refill(Reader *p) {
    while (!p->left) {
        char type[5];
        if (!end_chunk(p) || !start_chunk(p,type) || strcmp(type,"IDAT")) return 0;
    }
    p->pos=0;
    p->end=p->left>4096?4096:p->left;
    return read_part(p,p->block,p->end);
}

static unsigned take(Reader *p,int n) {
    while (p->nbits<n) {
        if (p->pos==p->end && !refill(p)) { p->bad=1; return 0; }
        p->bits|=(unsigned)p->block[p->pos++]<<p->nbits;
        p->nbits+=8;
    }
    unsigned value=p->bits&((1u<<n)-1);
    p->nbits-=n;
    p->bits>>=n;
    return value;
}

static int tree(Codes *c,const Byte *lengths,int n) {
    int offset[16],used=0,free_codes=1;
    memset(c->count,0,sizeof(c->count));
    c->limit=0;
    for (int i=0;i<n;i++) c->count[lengths[i]]++;
    for (int i=1;i<=15;i++) {
        free_codes=free_codes*2-c->count[i];
        if (free_codes<0) return 0;
        offset[i]=used;
        used+=c->count[i];
        if (c->count[i]) c->limit=i;
    }
    if (free_codes && c->limit>1) return 0;
    for (int i=0;i<n;i++) if (lengths[i]) c->symbol[offset[lengths[i]]++]=i;
    /* Короткие коды читаются за один поиск. Биты в байте идут от младшего к старшему */
    memset(c->prefix,0,sizeof(c->prefix));
    int code=0,index=0;
    for (int len=1;len<=LOOK_BITS;len++) {
        code*=2;
        for (int i=0;i<c->count[len];i++) {
            unsigned reverse=0;
            for (int k=0;k<len;k++) reverse=2*reverse+((code>>k)&1);
            int entry=(len<<9)|c->symbol[index++];
            for (int j=reverse;j<LOOK_SIZE;j+=1<<len) c->prefix[j]=entry;
            code++;
        }
    }
    return 1;
}

static int decode(Reader *p,const Codes *c) {
    while (p->nbits<LOOK_BITS) {
        if (p->pos==p->end && !refill(p)) { p->bad=1; return 0; }
        p->bits|=(unsigned)p->block[p->pos++]<<p->nbits;
        p->nbits+=8;
    }
    unsigned entry=c->prefix[p->bits&(LOOK_SIZE-1)];
    if (entry) {
        p->nbits-=entry>>9;
        p->bits>>=entry>>9;
        return entry&511;
    }
    int code=0,base=0;
    for (int i=1;i<=c->limit;i++) {
        if (!p->nbits) {
            if (p->pos==p->end && !refill(p)) break;
            p->bits=p->block[p->pos++];
            p->nbits=8;
        }
        code=2*code+(p->bits&1);
        p->bits>>=1;
        p->nbits--;
        if (code<c->count[i]) return c->symbol[base+code];
        code-=c->count[i];
        base+=c->count[i];
    }
    p->bad=1;
    return 0;
}

static int tables(Reader *p,int fixed) {
    Byte lens[320];
    int literals=288,distances=32;
    if (fixed) {
        for (int i=0;i<288;i++) lens[i]=i<144?8:i<256?9:i<280?7:8;
        memset(lens+288,5,32);
    } else {
        static const Byte order[]={16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
        literals=257+take(p,5);
        distances=1+take(p,5);
        int n=4+take(p,4),total=literals+distances;
        if (literals>286 || distances>30) return 0;
        memset(lens,0,19);
        for (int i=0;i<n;i++) lens[order[i]]=take(p,3);
        if (!tree(&p->literals,lens,19)) return 0;
        for (int i=0;i<total;) {
            int k=decode(p,&p->literals);
            if (p->bad || (k==16 && !i)) return 0;
            if (k<16) lens[i++]=k;
            else {
                int run=k==16?3+take(p,2):k==17?3+take(p,3):11+take(p,7);
                if (i+run>total) return 0;
                memset(lens+i,k==16?lens[i-1]:0,run);
                i+=run;
            }
        }
    }
    return !p->bad && lens[256] && tree(&p->literals,lens,literals) &&
           tree(&p->distances,lens+literals,distances);
}

static int paeth(int a,int b,int c) {
    int x=abs(b-c),y=abs(a-c),z=abs(a+b-2*c);
    if (x<=y && x<=z) return a;
    return y<=z?b:c;
}

static int pixel(Reader *p,int x) {
    int sample[4],r,g,b,a=255;
    if (p->depth<8) {
        int bit=x*p->depth;
        sample[0]=(p->row[bit/8]>>(8-p->depth-bit%8))&((1<<p->depth)-1);
    } else {
        const Byte *s=p->row+x*p->step;
        for (int i=0;i<p->channels;i++)
            sample[i]=p->depth==16?s[2*i]*256+s[2*i+1]:s[i];
    }
    if (p->type==3) {
        int n=sample[0];
        if (n>=p->colors) return -1;
        r=p->rgb[n*3]; g=p->rgb[n*3+1]; b=p->rgb[n*3+2]; a=p->alpha[n];
    } else {
        int shift=p->depth==16?8:0;
        if (p->type==0 || p->type==4) {
            r=g=b=p->depth<8?sample[0]*255/((1<<p->depth)-1):sample[0]>>shift;
            if (p->type==4) a=sample[1]>>shift;
            else if (p->transparent && sample[0]==p->key[0]) a=0;
        } else {
            r=sample[0]>>shift; g=sample[1]>>shift; b=sample[2]>>shift;
            if (p->type==6) a=sample[3]>>shift;
            else if (p->transparent && sample[0]==p->key[0] && sample[1]==p->key[1] && sample[2]==p->key[2]) a=0;
        }
    }
    if (a<255) {
        r=255-((255-r)*a+127)/255;
        g=255-((255-g)*a+127)/255;
        b=255-((255-b)*a+127)/255;
    }
    return desk_rgb(r,g,b);
}

static int finish_row(Reader *p) {
    Byte *s=p->row,*prev=p->prev;
    int step=p->step;
    if (p->filter==1) {
        for (int i=step;i<p->stride;i++) s[i]+=s[i-step];
    } else if (p->filter==2) {
        for (int i=0;i<p->stride;i++) s[i]+=prev[i];
    } else if (p->filter>=3) {
        for (int i=0;i<p->stride;i++) {
            int a=i<step?0:s[i-step],b=prev[i],c=i<step?0:prev[i-step];
            s[i]+=p->filter==3?(a+b)/2:paeth(a,b,c);
        }
    }
    desk_region *r=&p->r;
    if (p->line<r->h && p->y==r->y+p->line*r->height/r->h) {
        Byte *dst=p->out+p->line*r->w;
        if (p->type==2 && p->depth==8 && !p->transparent && r->width==r->w) {
            const Byte *rgb=s+3*r->x;
            for (int i=0;i<r->w;i++,rgb+=3) dst[i]=desk_rgb(rgb[0],rgb[1],rgb[2]);
        } else {
            for (int i=0;i<r->w;i++) {
                int x=r->x+i*r->width/r->w;
                int value=pixel(p,x);
                if (value<0) return 0;
                dst[i]=value;
            }
        }
        p->line++;
    }
    p->y++;
    p->row=prev; p->prev=s;
    p->x=0;
    return 1;
}

/* Применяем фильтры только к копии строки. Исходные байты ещё нужны для ссылок DEFLATE */
static int rows(Reader *p,int n) {
    unsigned sum=p->sum,adler=p->adler;
    for (int i=0;i<n;) {
        int end=i+4096<n?i+4096:n;
        while (i<end) {
            sum+=p->dict[i++];
            adler+=sum;
        }
        sum%=65521;
        adler%=65521;
    }
    p->sum=sum;
    p->adler=adler;
    for (int i=0;i<n;) {
        if (!p->x) {
            p->filter=p->dict[i++];
            if (p->filter>4) return 0;
            p->x=1;
        }
        int count=p->stride+1-p->x;
        if (count>n-i) count=n-i;
        memcpy(p->row+(p->x-1),p->dict+i,count);
        p->x+=count;
        i+=count;
        if (p->x>p->stride && !finish_row(p)) return 0;
    }
    return 1;
}

static int literal(Reader *p,int b) {
    if (p->produced>=p->expected) return 0;
    p->dict[p->produced++&(WINDOW_SIZE-1)]=b;
    return (p->produced&(WINDOW_SIZE-1)) || rows(p,WINDOW_SIZE);
}

static int repeat_bytes(Reader *p,int back,int length) {
    if (p->produced+length>p->expected) return 0;
    while (length) {
        int dst=p->produced&(WINDOW_SIZE-1);
        int n=length<WINDOW_SIZE-dst?length:WINDOW_SIZE-dst;
        int src=(dst+WINDOW_SIZE-back)&(WINDOW_SIZE-1);
        if (back==1) memset(p->dict+dst,p->dict[src],n);
        else for (int i=0;i<n;i++) p->dict[dst+i]=p->dict[(src+i)&(WINDOW_SIZE-1)];
        p->produced+=n;
        length-=n;
        if (dst+n==WINDOW_SIZE && !rows(p,WINDOW_SIZE)) return 0;
    }
    return 1;
}

static int inflate(Reader *p) {
    static const int lengths[]={3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,
        43,51,59,67,83,99,115,131,163,195,227,258};
    int header=take(p,8);
    int flags=take(p,8);
    if ((header&15)!=8 || header>127 || (flags&32) || (header*256+flags)%31) return 0;
    p->sum=1;
    int last;
    do {
        last=take(p,1);
        int kind=take(p,2);
        if (p->bad || kind==3) return 0;
        if (!kind) {
            take(p,p->nbits&7);
            int size=take(p,16);
            if ((int)take(p,16)!=65535-size) return 0;
            for (int i=0;i<size;i++) if (!literal(p,take(p,8)) || p->bad) return 0;
            continue;
        }
        if (!tables(p,kind==1)) return 0;
        for (;;) {
            int code=decode(p,&p->literals);
            if (p->bad || code>285) return 0;
            if (code==256) break;
            if (code<256) {
                if (!literal(p,code)) return 0;
                continue;
            }
            int i=code-257;
            int n=lengths[i]+(i<8 || i==28?0:take(p,i/4-1));
            int dist=decode(p,&p->distances);
            if (p->bad || dist>=30) return 0;
            int extra=dist/2-1;
            int back=dist<4?dist+1:((2+(dist&1))<<extra)+1+take(p,extra);
            if (p->bad || back>p->produced || back>(256<<(header>>4))) return 0;
            if (!repeat_bytes(p,back,n)) return 0;
        }
    } while (!last);
    if (p->produced!=p->expected || !rows(p,p->produced&(WINDOW_SIZE-1))) return 0;
    take(p,p->nbits&7);
    unsigned check=0;
    for (int i=0;i<4;i++) check=check*256+take(p,8);
    return !p->bad && p->pos==p->end && !p->left &&
           check==((p->adler%65521)<<16 | (p->sum%65521));
}

static int read_png(Reader *p,desk_region *r,Byte *data) {
    char type[5];
    Byte h[13];
    for (unsigned i=0;i<256;i++) {
        unsigned c=i;
        for (int j=0;j<8;j++) c=(c>>1)^((c&1)?0xedb88320u:0);
        p->crc[i]=c;
    }
    if (fread(h,1,8,p->f)!=8 || memcmp(h,"\211PNG\r\n\032\n",8) ||
        !start_chunk(p,type) || strcmp(type,"IHDR") || p->left!=13 ||
        !read_part(p,h,13) || !end_chunk(p)) return PNG_DAMAGED;
    unsigned w=number(h),height=number(h+4);
    if (!w || !height || w>4096 || height>4096 || w*height>4194304) return PNG_SIZE;
    p->depth=h[8];
    p->type=h[9];
    if (h[10] || h[11] || h[12]) return PNG_FORMAT;
    int t=p->type,d=p->depth;
    if (t==0 || t==3) p->channels=1;
    else if (t==2) p->channels=3;
    else if (t==4) p->channels=2;
    else if (t==6) p->channels=4;
    else return PNG_FORMAT;
    if (d!=8 && !(d==16 && t!=3) && !(p->channels==1 && (d==1 || d==2 || d==4))) return PNG_FORMAT;
    r->original_w=w;
    r->original_h=height;
    if (!data) return 0;
    if (desk_region_fit(r)) return PNG_DAMAGED;
    p->r=*r;
    if (!p->r.width) p->r.width=w;
    if (!p->r.height) p->r.height=height;
    p->out=data;
    p->step=(p->channels*d+7)/8;
    p->stride=(w*p->channels*d+7)/8;
    p->expected=(p->stride+1)*height;
    p->row=malloc(p->stride);
    p->prev=calloc(p->stride,1);
    if (!p->row || !p->prev) return -12;
    memset(p->alpha,255,256);
    int decoded=0;
    while (start_chunk(p,type)) {
        int n=p->left;
        if (!strcmp(type,"IEND")) return decoded && !n && end_chunk(p)?0:PNG_DAMAGED;
        if (!strcmp(type,"IDAT")) {
            if (t==3 && !p->colors) return PNG_DAMAGED;
            if (decoded) { if (n) return PNG_DAMAGED; }
            else if (!inflate(p)) return PNG_DAMAGED;
            decoded=1;
        } else if (!strcmp(type,"PLTE")) {
            if (decoded || p->colors || !n || n%3 || n>768 || t==0 || t==4 ||
                (t==3 && n/3>(1<<d)) || !read_part(p,p->rgb,n)) return PNG_DAMAGED;
            p->colors=n/3;
        } else if (!strcmp(type,"tRNS")) {
            if (decoded || p->transparent) return PNG_DAMAGED;
            p->transparent=1;
            if (t==3) {
                if (!n || n>p->colors || !read_part(p,p->alpha,n)) return PNG_DAMAGED;
            } else {
                if (!((t==0 && n==2) || (t==2 && n==6)) || !read_part(p,h,n)) return PNG_DAMAGED;
                for (int i=0;i<n/2;i++) p->key[i]=h[2*i]*256+h[2*i+1];
            }
        } else {
            if (!(type[0]&32)) return PNG_FORMAT;
            while (p->left) if (!read_part(p,p->block,p->left<4096?p->left:4096)) return PNG_DAMAGED;
        }
        if (!end_chunk(p)) return PNG_DAMAGED;
    }
    return PNG_DAMAGED;
}

int png_read(desk_region *r,Byte *data,const char *name) {
    FILE *f=fopen(name,"rb");
    if (!f) return -2;
    Reader *p=calloc(1,sizeof(Reader));
    if (!p) { fclose(f); return -12; }
    p->f=f;
    int rc=read_png(p,r,data);
    free(p->row);
    free(p->prev);
    free(p);
    fclose(f);
    return rc;
}

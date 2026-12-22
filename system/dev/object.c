#include "object.h"
#include <d2_app.h>
#ifdef D2_GUEST
#include <d2_os.h>
#include <fcntl.h>
#include <unistd.h>
static char temp[512],scratch[256];
static int raw_fd=-1;

static void discard_raw(void) {
    if (raw_fd<0) return;
    close(raw_fd);
    raw_fd=-1;
    remove(scratch);
}
static int output_fd=-1;
#endif

void fail(const char *format,...) {
#ifdef D2_GUEST
    discard_raw();
    if (output_fd>=0) {
        close(output_fd);
        remove(temp);
    }
#endif
    va_list ap;
    va_start(ap,format);
    vfprintf(stderr,format,ap);
    va_end(ap);
    fputc('\n',stderr);
    exit(1);
}

void *zero(size_t bytes) {
    void *p=calloc(1,bytes?bytes:1);
    if (!p) fail("Недостаточно памяти для сборки");
    return p;
}

void reserve(Buffer *b,unsigned n) {
    if (n>MAX_FILE || b->n>MAX_FILE-n) fail("Превышен размер файла");
    if (b->n+n<=b->cap) return;
    unsigned cap=b->cap?b->cap:256;
    while (cap<b->n+n) cap*=2;
    b->p=realloc(b->p,cap);
    if (!b->p) fail("Недостаточно памяти для секции");
    b->cap=cap;
}

void put(Buffer *b,const void *data,unsigned len) {
    if (!len) return;
    reserve(b,len);
    memcpy(b->p+b->n,data,len);
    b->n+=len;
}
void addstr(Buffer *b,const char *s) { put(b,s,strlen(s)+1); }

int same_file(const char *a,const char *b) {
    if (!strcasecmp(a,b)) return 1;
#ifdef D2_GUEST
    int id=d2_request(D2_STAT,0,0,D2_STAT_ID,a,strlen(a)+1,0);
    if (id>0) return id==d2_request(D2_STAT,0,0,D2_STAT_ID,b,strlen(b)+1,0);
#endif
    return 0;
}

/* Необязательная подсказка для одиночного исходника. --kind важнее */
int source_kind(const char *path) {
    FILE *f=fopen(path,"rb");
    if (!f) return D2_CONSOLE;
    int kind=d2_source_kind(f);
    fclose(f);
    return kind;
}
void byte(Buffer *b,unsigned x) { reserve(b,1); b->p[b->n++]=x; }
void word(Buffer *b,unsigned x) { byte(b,x); byte(b,x>>8); }
void number(Buffer *b,unsigned x) { word(b,x); word(b,x>>16); }
void patch(Byte *p,unsigned n) {
    p[0]=n; p[1]=n>>8; p[2]=n>>16; p[3]=n>>24;
}
unsigned get32(const Byte *p) { return p[0]+256u*p[1]+65536u*p[2]+16777216u*p[3]; }

void read_input(Input *in,const char *path) {
    FILE *f=fopen(path,"rb");
    if (!f || fseek(f,0,SEEK_END)) fail("Не открыть %s",path);
    long n=ftell(f);
    if (n<=0 || n>(long)MAX_FILE || fseek(f,0,SEEK_SET)) fail("Недопустимый размер %s",path);
    in->path=path;
    in->len=n;
    in->p=zero(n);
    if (fread(in->p,1,n,f)!=(unsigned)n || fclose(f)) fail("Ошибка чтения %s",path);
}

#ifdef D2_GUEST
/* Выходной файл становится виден под своим именем только после проверки */
int begin_output(const char *path) {
    const char *part=strrchr(path,'/');
    int prefix=part?(int)(part-path+1):(path[0] && path[1]==':'?2:0);
    if (strlen(path)>=240) fail("Длинное имя %s",path);
    memcpy(temp,path,prefix);
    int fd=-1;
    for (int i=0;i<32 && fd<0;i++) {
        snprintf(temp+prefix,16,"CC%02d.TMP",i);
        if (!strcasecmp(temp,path)) continue;
        fd=open(temp,O_RDWR|O_CREAT|O_EXCL|O_TRUNC,0666);
    }
    if (fd<0) fail("Не создать временный файл для %s",path);
    output_fd=fd;
    return fd;
}

int repack_output(const char *path) {
    strcpy(scratch,temp);
    raw_fd=output_fd;
    output_fd=-1;
    return begin_output(path);
}

void finish_output(const char *path) {
    discard_raw();
    int err=close(output_fd);
    output_fd=-1;
    if (err) { remove(temp); fail("Не записать %s",path); }
    int len=strlen(temp)+1;
    strcpy(temp+len,path);
    if (d2_request(D2_RENAME,0,0,D2_RENAME_REPLACE,temp,len+strlen(path)+1,0)) {
        remove(temp);
        fail("Не заменить %s",path);
    }
}
#endif

void publish(const char *path,const void *data,unsigned bytes) {
#ifdef D2_GUEST
    int fd=begin_output(path);
    if (write(fd,data,bytes)!=(int)bytes) fail("Не записать %s",path);
    finish_output(path);
#else
    char temp[512];
    if (snprintf(temp,sizeof(temp),"%s.tmp",path)>=(int)sizeof(temp)) fail("Длинное имя %s",path);
    FILE *f=fopen(temp,"wb");
    if (!f) fail("Не создать %s",temp);
    unsigned n=fwrite(data,1,bytes,f);
    if (fclose(f) || n!=bytes) { remove(temp); fail("Не записать %s",path); }
    if (rename(temp,path)) {
        remove(temp);
        fail("Не заменить %s",path);
    }
#endif
}

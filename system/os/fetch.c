#include "system.h"
#include "package.h"
#include "version.h"
#include "channel.h"
#include "update.h"
#include <d2_crypto.h>
#include <d2_net.h>
#include <pek_json.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

enum { PART=512*1024, PARTS=FS_LIMIT*512/PART, INDEX_SIZE=16384 };

typedef struct {
    unsigned size;
    unsigned char hash[32];
} Part;

static Part parts[PARTS];
static unsigned count,unpacked;
static int flat;
static unsigned char *block;
static char cache[80];
static UpdateInfo *progress;

static int decode(const char *text,unsigned char *out) {
    if (strlen(text)!=64) return 0;
    for (int i=0;i<32;i++) {
        unsigned byte=0;
        for (int k=0;k<2;k++) {
            int c=*text++;
            if (c>='0' && c<='9') c-='0';
            else if (c>='a' && c<='f') c=c-'a'+10;
            else return 0;
            byte=byte*16+c;
        }
        out[i]=byte;
    }
    return 1;
}

int update_key(UpdateInfo *info,const unsigned char *key) {
    unsigned char hash[32];
    if (d2_sha256(key,32,hash)) return UP_CRYPTO;
    for (int i=0;i<32;i++) snprintf(info->key+i*2,3,"%02x",(unsigned)key[i]);
    char *p=info->fingerprint;
    for (int i=0;i<16;i++) {
        if (i && !(i%2)) *p++=' ';
        snprintf(p,3,"%02x",(unsigned)hash[i]);
        p+=2;
    }
    return 0;
}

int update_field(char *dest,unsigned cap,const char *s) {
    if (strlen(s)>=cap) return 0;
    for (const char *p=s;*p;p++) if ((unsigned char)*p<32) return 0;
    strcpy(dest,s);
    return 1;
}

static int app_description(const pek_json *nodes) {
    const char *id=pek_text(nodes,"id"),*minimum=pek_text(pek_get(nodes,"requires"),"pekos");
    if (!bundle_id(id) || bundle_version(minimum)<0 || strcmp(progress->url,pek_text(nodes,"update")) ||
        (progress->id[0] && strcmp(progress->id,id))) return UP_DATA;
    if (!update_field(progress->title,sizeof(progress->title),pek_text(nodes,"title")) || !progress->title[0] ||
        !update_field(progress->notes,sizeof(progress->notes),pek_text(nodes,"notes")) ||
        !update_field(progress->author,sizeof(progress->author),pek_text(nodes,"author")) ||
        !update_field(progress->entry,sizeof(progress->entry),pek_text(nodes,"entry"))) return UP_DATA;
    strcpy(progress->id,id);
    strcpy(progress->minimum,minimum);
    if (!strncmp(id,"peka.",5) && strcmp(progress->key,PEK_PUBLIC_KEY)) return UP_PUBLISHER;
    return 0;
}

/* У крупных пакетов 256 хешей в Base64 помещаются в подписанные 16 КиБ. */
static int compact_parts(const char *s,unsigned size) {
    static const char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    count=(size+PART-1)/PART;
    unsigned bytes=count*32,bits=0,value=0,pos=0;
    if (strlen(s)!=4*((bytes+2)/3)) return 0;
    for (unsigned i=0;i<count;i++) parts[i].size=i+1<count?PART:size-i*PART;
    while (pos<bytes) {
        if (!*s) return 0;
        const char *digit=strchr(alphabet,*s++);
        if (!digit) return 0;
        value=(value<<6)|(digit-alphabet);
        bits+=6;
        if (bits>=8) {
            bits-=8;
            parts[pos/32].hash[pos%32]=(unsigned char)(value>>bits);
            pos++;
        }
    }
    return !(value&((1u<<bits)-1)) && !strcmp(s,bits==4?"==":bits==2?"=":"");
}

static int parse_index(char *s,unsigned length,int machine) {
    unsigned char key[32],digest[32];
    int app=progress->app;
    if (app) {
        if (length<=96) return UP_SIGNATURE;
        memcpy(key,s,32);
        if (update_key(progress,key)) return UP_CRYPTO;
        s+=32;
        length-=32;
    } else if (!decode(PEK_PUBLIC_KEY,key)) return UP_SIGNATURE;
    if (length<=64 || d2_ed25519_verify(key,s+64,length-64,s)!=1) return UP_SIGNATURE;
    if (memchr(s+64,0,length-64)) return UP_DATA;
    s[length]=0;
    pek_json nodes[384];
    if (!pek_parse(s+64,nodes,384) || pek_count(nodes,"format")!=1 ||
        strcmp(pek_text(nodes,"product"),app?"app":"pekos")) return UP_DATA;
    const char *v=pek_text(nodes,"version");
    flat=app && !strcmp(pek_text(nodes,"layout"),"flat");
    int minimum=app?0:bundle_version(pek_text(pek_get(nodes,"requires"),"computer"));
    if (bundle_version(v)<0 || minimum<0) return UP_DATA;
    if (app) {
        int rc=app_description(nodes);
        if (rc) return rc;
    }
    strcpy(progress->version,v);
    const pek_json *image=pek_get(nodes,"image");
    const pek_json *list=pek_get(image,"parts");
    unsigned left=pek_count(image,"size");
    const char *hash=pek_text(image,"sha256");
    if (left<(app?512:FS_FIRST*512) || left>(app?PARTS:32)*PART || left%512 || !decode(hash,digest) ||
        strcmp(pek_text(image,"name"),app?"app.pek":"install.img")) return UP_DATA;
    progress->size=left;
    unpacked=app && pek_get(image,"unpacked")?pek_count(image,"unpacked"):left;
    if (unpacked<FS_FIRST*512 || unpacked>FS_LIMIT*512 || unpacked<left || unpacked%512) return UP_DATA;
    count=0;
    if (!list) {
        if (!app || !compact_parts(pek_text(image,"hashes"),left)) return UP_DATA;
        left=0;
    } else if (list->type!='[') return UP_DATA;
    else for (const pek_json *p=list+1;p<list->after;p=p->after) {
        char name[24];
        snprintf(name,sizeof(name),app?"app-%02u.part":"install-%02u.part",count);
        unsigned size=left>PART?PART:left;
        if (!size || count>=PARTS || strcmp(pek_text(p,"name"),name) ||
            pek_count(p,"size")!=size || !decode(pek_text(p,"sha256"),parts[count].hash)) return UP_DATA;
        parts[count++].size=size;
        left-=size;
    }
    if (left) return UP_DATA;
    strcpy(cache,app?"C:/temp/app-":"C:/temp/pekos-");
    strncat(cache,hash,24);
    strcat(cache,".part");
    return minimum>machine?UP_MACHINE:0;
}

enum { URL_LIMIT=4096, REDIRECT=-416 };

/* Временную ссылку на файл выпуска не сохраняем. Новый узел проходит обычное разрешение роутера */
static int location(int fd,char *next) {
    char *fields=malloc(D2_NET_MTU+1);
    if (!fields) return -12;
    int n=d2_http_headers(fd,fields,D2_NET_MTU);
    int result=n<0?n:-71;
    if (n>0) {
        fields[n]=0;
        for (char *p=fields;p && *p;) {
            char *end=strchr(p,'\n');
            if (end) *end++=0;
            if (!strncasecmp(p,"Location:",9)) {
                p+=9;
                while (*p==' ' || *p=='\t') p++;
                unsigned length=strlen(p);
                while (length && (p[length-1]=='\r' || p[length-1]==' ' || p[length-1]=='\t')) p[--length]=0;
                if (length>URL_LIMIT || strncmp(p,"https://",8)) break;
                strcpy(next,p);
                result=REDIRECT;
                break;
            }
            p=end;
        }
    }
    free(fields);
    return result;
}

static int response(int fd,void *buffer,unsigned limit,unsigned done,char *next) {
    int ready=d2_net_wait(fd,D2_NET_READY|D2_NET_ASK,0);
    if (ready==D2_NET_ASK && update_status(UP_ASK,done)) return UP_STOP;
    for (int i=0;!ready || ready==D2_NET_ASK;i++) {
        if (i>=600) return -110;
        if (update_cancelled()) return UP_STOP;
        ready=d2_net_wait(fd,D2_NET_READY,200);
    }
    if (ready<0) return ready;
    int code=d2_http_status(fd);
    if (code==301 || code==302 || code==303 || code==307 || code==308) return location(fd,next);
    if (code!=200) {
        if (code<0) return code;
        snprintf(progress->reason,sizeof(progress->reason),"Не удалось загрузить обновление. HTTP %d",code);
        return -71;
    }
    unsigned used=0;
    for (;;) {
        if (update_cancelled()) return UP_STOP;
        unsigned n=limit+1-used;
        if (n>D2_NET_MTU) n=D2_NET_MTU;
        int got=d2_net_read(fd,(unsigned char *)buffer+used,n);
        if (got<=0) return got?got:(int)used;
        used+=got;
        if (used>limit) return -90;
    }
}

static int download(const char *url,void *buffer,unsigned limit,unsigned done) {
    char next[URL_LIMIT+1];
    for (int i=0;i<5;i++) {
        int fd=d2_http_open("GET",url,"User-Agent: PekOS/" PEK_VERSION "\nAccept: application/octet-stream",NULL,0,30000);
        if (fd<0) return fd;
        int rc=response(fd,buffer,limit,done,next);
        d2_net_close(fd);
        if (rc==FS_IO) strcpy(progress->reason,"Нет ответа от сервера обновлений");
        if (rc!=REDIRECT) return rc;
        url=next;
    }
    strcpy(progress->reason,"Слишком много перенаправлений");
    return -71;
}

static int has_crypto(void) {
    int caps=d2_machine_caps();
    return caps>=0 && (caps&D2_CAP_CRYPTO);
}

int fetch_catalog(UpdateInfo *info,char *buffer,unsigned limit) {
    progress=info;
    if (!has_crypto()) return UP_CRYPTO;
    if (update_status(UP_CHECK,0)) return UP_STOP;
    char url[LINE];
    snprintf(url,sizeof(url),"%s/catalog.bin",info->url);
    return download(url,buffer,limit,0);
}

static int matches(const Part *part) {
    unsigned char digest[32];
    return !d2_sha256(block,part->size,digest) && !memcmp(part->hash,digest,sizeof(digest));
}

static int read_part(int fd,unsigned i) {
    if (lseek(fd,i*PART,SEEK_SET)<0) return -errno;
    int n=read(fd,block,parts[i].size);
    if (n<0) return -errno;
    return (unsigned)n==parts[i].size && matches(&parts[i])?0:UP_IMAGE;
}

static int store(int fd,unsigned loaded) {
    for (unsigned i=0;i<count;i++) {
        unsigned pos=i*PART,n=parts[i].size;
        if (update_cancelled() || update_status(UP_DOWNLOAD,pos)) return UP_STOP;
        if (loaded>=pos+n) {
            int rc=read_part(fd,i);
            if (!rc) continue;
            if (rc!=UP_IMAGE) return rc;
        }
        char url[LINE];
        if (flat) snprintf(url,sizeof(url),"%s/app-%02u.part",progress->url,i);
        else snprintf(url,sizeof(url),"%s/%s/%s-%02u.part",progress->app?progress->url:PEK_CHANNEL,
                 progress->version,progress->app?"app":"install",i);
        int got=download(url,block,n,pos);
        if (got<0) return got;
        if ((unsigned)got!=n || !matches(&parts[i])) return UP_IMAGE;
        if (lseek(fd,pos,SEEK_SET)<0) return -errno;
        int saved=write(fd,block,n);
        if (saved!=(int)n) return errno?-errno:FS_IO;
    }
    return 0;
}

/* Читаем с диска заново. До конца установки этот же дескриптор закрывает файл от записи */
static int apply(int fd,d2_drive *disk) {
    if (lseek(fd,0,SEEK_END)!=(int)progress->size) return UP_IMAGE;
    if (update_status(UP_VERIFY,progress->size)) return UP_STOP;
    for (unsigned i=0;i<count;i++) {
        if (update_cancelled()) return UP_STOP;
        int rc=read_part(fd,i);
        if (rc) return rc;
    }
    if (update_cancelled() || update_status(UP_INSTALL,progress->size)) return UP_STOP;
    if (progress->app) return app_apply(fd,disk,progress);
    return install_image(fd,disk,progress->version);
}

static int upgrade(d2_drive *disk,int accepted) {
    struct stat s;
    int found=!stat(cache,&s);
    if (!found && errno!=ENOENT) return -errno;
    if (found && ((unsigned)s.st_size>progress->size || !(s.st_mode&0100000))) return FS_INVALID;
    unsigned loaded=found?s.st_size:0;
    if (disk->free_bytes<progress->size-loaded+unpacked) return FS_FULL;
    if (!found && !disk->free_entries) return FS_CATALOG;
    if (!accepted && update_status(UP_AVAILABLE,0)) return UP_STOP;
    d2_drive current;
    if (d2_disk_info(C,&current) || current.generation!=disk->generation) return FS_CHANGED;
    if (current.free_bytes<progress->size-loaded+unpacked) return FS_FULL;
    if (!block) block=malloc(PART+1);
    if (!block) return -12;
    int fd=open(cache,found?O_RDWR:O_RDWR|O_CREAT|O_EXCL);
    if (fd<0) return -errno;
    int rc=store(fd,loaded);
    if (close(fd) && !rc) rc=FS_IO;
    if (!rc) {
        fd=open(cache,O_RDONLY);
        if (fd<0) return -errno;
        rc=apply(fd,disk);
        close(fd);
    }
    if ((!rc || rc==UP_STOP) && !d2_disk_info(C,&current) && current.generation==disk->generation)
        remove(cache);
    return rc || progress->app?rc:update_status(UP_DONE,progress->size);
}

int update_online(UpdateInfo *info,int check_only) {
    progress=info;
    d2_drive disk;
    char installed[24];
    if (d2_disk_info(C,&disk) || !disk.mounted || !disk.boot ||
        !installed_version(installed) || bundle_version(installed)<0) return UP_DISK;
    if (strcmp(installed,PEK_VERSION) || !running_version_matches(installed)) return UP_REBOOT;
    int machine=d2_machine_version();
    if (machine<0) return UP_MACHINE;
    if (!has_crypto()) return UP_CRYPTO;
    if (update_status(UP_CHECK,0)) return UP_STOP;
    char raw[64+INDEX_SIZE+1];
    int n=download(PEK_CHANNEL "/index.bin",raw,sizeof(raw)-1,0);
    if (n<0) return n;
    int rc=parse_index(raw,n,machine);
    if (rc) return rc;
    if (bundle_version(info->version)<=bundle_version(installed)) {
        strcpy(info->version,installed);
        return update_status(UP_CURRENT,0);
    }
    if (check_only) return update_status(UP_AVAILABLE,0);
    if (!disk.writable) return FS_RO;
    return upgrade(&disk,0);
}

int read_index(UpdateInfo *info,char *buffer,unsigned limit) {
    progress=info;
    if (!has_crypto()) return UP_CRYPTO;
    if (update_status(UP_CHECK,0)) return UP_STOP;
    char url[LINE];
    snprintf(url,sizeof(url),"%s/index.bin",info->url);
    return download(url,buffer,limit,0);
}

int index_data(UpdateInfo *info,char *buffer,int length) {
    progress=info;
    return length<0?length:parse_index(buffer,length,0);
}

int app_index(UpdateInfo *info) {
    char raw[96+INDEX_SIZE+1];
    int rc=index_data(info,raw,read_index(info,raw,sizeof(raw)-1));
    if (!rc && bundle_version(info->minimum)>bundle_version(PEK_VERSION)) return UP_MINIMUM;
    return rc;
}

int app_download(d2_drive *disk,int accepted) {
    if (!disk->writable) return FS_RO;
    return upgrade(disk,accepted);
}

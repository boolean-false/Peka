#include "system.h"
#include "package.h"
#include "bundle.h"
#include <d2_app.h>
#include <sys/stat.h>
#include <errno.h>

typedef struct {
    d2_batch batch;
    unsigned required,bytes;
    int system,keep_desktop,release,image;
    char stock[1024];
} Package;

int running_version_matches(const char *version) {
    char running[24]={0};
    int rc=d2_request(D2_OS_VERSION,0,0,0,running,0,sizeof(running));
    return !rc && memchr(running,0,sizeof(running)) && !strcmp(running,version);
}

int version_number(const char *s) {
    int number=0;
    for (int i=0;i<3;i++) {
        if (i && *s++!='.') return -1;
        if (*s<'0' || *s>'9') return -1;
        int part=0;
        do {
            part=10*part+(*s++-'0');
            if (part>999) return -1;
        } while (*s>='0' && *s<='9');
        number=number*1000+part;
    }
    return !*s || *s=='\r' || *s=='\n'?number:-1;
}

/* Установщик знает, в каком выпуске приложение появилось впервые.
   Рабочему столу для поиска программ этот список не нужен */
static int include_app(const Package *p,const d2_dirent *e) {
    char path[LINE];
    if (e->type==FS_DIR) {
        snprintf(path,LINE,"C:/apps/%s",e->name);
        Bundle app;
        if (!bundle_read(&app,path) && *app.id && *app.version) return 0;
        snprintf(path,LINE,"C:/apps/%s/%s.d2",e->name,e->name);
    }
    else snprintf(path,LINE,"C:/apps/%s",e->name);
    struct stat s;
    if (!stat(path,&s)) return 1;
    if (errno!=ENOENT) return -errno;
    int len=strlen(e->name);
    for (const char *q=p->stock;q && *q;) {
        if (!strncasecmp(q,e->name,len) && q[len]=='=') {
            int first=version_number(q+len+1);
            return first<0?FS_INVALID:first>p->release;
        }
        q=strchr(q,'\n');
        if (q) q++;
    }
    return 0;
}

static int next_file(int image,const char *path,int cursor,d2_dirent *e) {
    if (!image) return d2_next(path,cursor,e);
    union { char name[LINE]; d2_dirent entry; } u;
    strcpy(u.name,path+2);
    int rc=d2_request(D2_IMAGE,image,cursor,D2_IMAGE_NEXT,&u,strlen(u.name)+1,sizeof(*e));
    if (rc>0) *e=u.entry;
    return rc;
}

static int scan(Package *p,char *path,int parent,int depth) {
    if (depth>48) return FS_LONG;
    unsigned len=strlen(path);
    int cursor=0;
    d2_dirent e;
    while ((cursor=next_file(p->image,path,cursor,&e))>0) {
        if (!depth && (!strcasecmp(e.name,"SETUP.D2") || !strcasecmp(e.name,"README.TXT")) &&
            p->system>=0) continue;
        if (p->keep_desktop && !strcasecmp(path,"A:/HOME/") && !strcasecmp(e.name,"DESKTOP")) continue;
        if (p->stock[0] && !strcasecmp(path,"A:/apps/")) {
            int install=include_app(p,&e);
            if (install<0) return install;
            if (!install) continue;
        }
        int id=d2_batch_add(&p->batch,e.type==FS_DIR?0:cursor,parent,e.name);
        if (id<0) return id;
        if (len+strlen(e.name)+2>LINE) return FS_LONG;
        strcpy(path+len,e.name);
        if (e.type==FS_DIR) {
            strcat(path,"/");
            int err=scan(p,path,id,depth+1);
            if (err) return err;
        } else {
            p->bytes+=e.size;
            if (p->system>0 && e.flags) {
                static const char *files[]={"SYS/KERNEL.D2","SYS/INIT.D2","BIN/SHELL.D2","BIN/UPDATE.D2"};
                for (int i=0;i<4;i++) if (!strcasecmp(path+3,files[i])) {
                    p->required|=1u<<i;
                    if (!i) p->batch.boot=id;
                }
            }
        }
        path[len]=0;
    }
    return cursor;
}

static int directories(d2_batch *b,const char *folder) {
    int parent=0;
    while (*folder) {
        if (*folder=='/' || *folder=='\\') { folder++; continue; }
        char name[FS_NAMES];
        int n=0;
        while (*folder && *folder!='/' && *folder!='\\') {
            if (n==FS_NAMES-1) return FS_LONG;
            name[n++]=*folder++;
        }
        name[n]=0;
        parent=d2_batch_add(b,0,parent,name);
        if (parent<0) return parent;
    }
    return parent;
}

static int install(const d2_drive *source,const d2_drive *target,int mode,int image) {
    Package p={.system=1,.image=image};
    if (mode==D2_UPGRADE) {
        char version[24];
        const char *old=installed_version(version);
        if (!old) return FS_INVALID;
        p.release=version_number(old);
        if (p.release<0) return FS_INVALID;
        int n;
        if (image) {
            strcpy(p.stock,"/sys/stock.ini");
            n=d2_request(D2_IMAGE,image,0,D2_IMAGE_READ,p.stock,strlen(p.stock)+1,sizeof(p.stock));
        } else {
            FILE *f=fopen("A:/sys/stock.ini","rb");
            if (!f) return -errno;
            n=fread(p.stock,1,sizeof(p.stock),f);
            if (ferror(f)) n=FS_IO;
            fclose(f);
        }
        if (n<0) return n;
        if (!n || n==sizeof(p.stock)) return FS_INVALID;
        p.stock[n]=0;
    }
    struct stat desktop;
    p.keep_desktop=mode!=D2_REBUILD && !stat("C:/HOME/DESKTOP",&desktop) && (desktop.st_mode&0040000);
    char path[LINE]="A:/";
    d2_batch_begin(&p.batch,A,C,source->revision,"/");
    int err=scan(&p,path,0,0);
    if (err) return err;
    if (p.required!=15) return FS_INVALID;
    static const char *dirs[]={"games","home/desktop","home/documents","home/pictures","temp"};
    for (unsigned i=0;i<sizeof(dirs)/sizeof(*dirs);i++) {
        int dir=directories(&p.batch,dirs[i]);
        if (dir<0) return dir;
    }
    if (image) {
        unsigned n=sizeof(p.batch)-sizeof(p.batch.items)+p.batch.count*sizeof(d2_entry);
        return d2_request(D2_IMAGE,image,target->generation,D2_IMAGE_APPLY,&p.batch,n,0);
    }
    return d2_batch_apply(&p.batch,source->generation,target->generation,mode);
}

int install_system(const d2_drive *source,const d2_drive *target,int mode) {
    return install(source,target,mode,0);
}

int install_image(int fd,const d2_drive *target,const char *version) {
    d2_drive src={0};
    int rc=d2_request(D2_IMAGE,fd,32768,D2_IMAGE_MOUNT,&src.revision,0,sizeof(src.revision));
    if (rc) return rc;
    d2_app_header header;
    d2_app app;
    strcpy((char *)header.head,"/sys/init.d2");
    rc=d2_request(D2_IMAGE,fd,0,D2_IMAGE_READ,&header,sizeof("/sys/init.d2"),sizeof(header));
    if (rc<0) return rc;
    if (rc!=sizeof(header) || !d2_app_decode(&header,&app) ||
        strncmp(app.title,"PekOS ",6) || strcmp(app.title+6,version)) return FS_INVALID;
    char installed[24];
    if (!installed_version(installed) || version_number(installed)>=version_number(version)) return FS_CHANGED;
    return install(&src,target,D2_UPGRADE,fd);
}

const char *installed_version(char *version) {
    d2_app meta;
    d2_dirent e;
    int i=0;
    while ((i=d2_next("C:/sys",i,&e))>0) {
        if (strcasecmp(e.name,"kernel.d2") || !(e.flags&FS_SYSTEM)) continue;
        if (!d2_app_info("C:/sys/init.d2",&meta) || strncmp(meta.title,"PekOS ",6)) return "?";
        snprintf(version,24,"%s",meta.title+6);
        return version;
    }
    return NULL;
}

int install_files(const d2_drive *source,const d2_drive *target,const char *folder,unsigned *bytes) {
    Package p={0};
    char path[LINE]="A:/";
    d2_batch_begin(&p.batch,A,C,source->revision,"/");
    int dir=directories(&p.batch,folder);
    if (dir<0) return dir;
    int err=scan(&p,path,dir,0);
    if (err) return err;
    if (bytes) { *bytes=p.bytes; return 0; }
    return d2_batch_apply(&p.batch,source->generation,target->generation,D2_MERGE);
}

static int drive(const char *path) {
    return d2_drive_index(*path);
}

/* Один верхний объект публикуется целиком, включая файлы во вложенных папках */
int begin_copy(const char *source,const char *target,int directory,int replace,unsigned src_gen,unsigned dst_gen) {
    if (strlen(source)+2>LINE || source[1]!=':' || target[1]!=':') return FS_INVALID;
    int from=drive(source),to=drive(target);
    d2_drive src,dst;
    if (d2_disk_info(from,&src) || d2_disk_info(to,&dst) ||
        src.generation!=src_gen || dst.generation!=dst_gen) return FS_CHANGED;
    Package *p=calloc(1,sizeof(*p));
    if (!p) return -12;
    p->system=-1;
    char path[LINE];
    strcpy(path,target+2);
    char *name=NULL;
    for (char *s=path;*s;s++) if (*s=='/' || *s=='\\') name=s+1;
    int err=FS_INVALID;
    if (name && *name) {
        char file[LINE];
        strcpy(file,name);
        *name=0;
        err=d2_batch_begin(&p->batch,from,to,src.revision,path);
        if (!err && directory) {
            err=d2_batch_add(&p->batch,0,0,file);
            if (err>0) {
                strcpy(path,source);
                strcat(path,"/");
                err=scan(p,path,1,0);
            }
        } else if (!err) {
            int id=d2_request(D2_STAT,0,0,D2_STAT_ID,source,strlen(source)+1,0);
            if (id<1) err=id?id:FS_INVALID;
            else {
                err=d2_batch_add(&p->batch,(id-1)%FS_SLOTS,0,file);
                if (err>0) err=0;
            }
        }
        if (!err) err=d2_batch_apply(&p->batch,src_gen,dst_gen,replace?D2_COPY_REPLACE:D2_COPY_BEGIN);
    }
    free(p);
    return err;
}

#include "system.h"
#include "package.h"
#include "version.h"
#include "channel.h"
#include "update.h"
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

static int target(d2_drive *d) {
    char v[24];
    if (d2_disk_info(C,d) || !d->mounted || !d->boot || !installed_version(v)) return UP_DISK;
    if (strcmp(v,PEK_VERSION) || !running_version_matches(v)) return UP_REBOOT;
    return d->writable?0:FS_RO;
}

static int read_publisher(const char *id,Publisher *owner) {
    memset(owner,0,sizeof(*owner));
    if (!*id) return 0;
    char path[80];
    snprintf(path,sizeof(path),"C:/sys/key-%s",id);
    struct stat s;
    if (stat(path,&s)) return errno==ENOENT?0:-errno;
    if ((s.st_mode&0222) || s.st_size!=sizeof(*owner)) return UP_PUBLISHER;
    FILE *f=fopen(path,"rb");
    if (!f) return -errno;
    unsigned n=fread(owner,1,sizeof(*owner),f);
    fclose(f);
    if (n!=sizeof(*owner) || owner->key[64] || owner->url[APP_URL-1] || owner->version[11] ||
        !*owner->key || bundle_version(owner->version)<0) return UP_PUBLISHER;
    return 0;
}

static int identify(UpdateInfo *u) {
    Publisher owner;
    int err=read_publisher(u->id,&owner);
    if (err) return err;
    if (owner.key[0]) {
        if (strcmp(u->url,owner.url) || strcmp(u->key,owner.key)) return UP_PUBLISHER;
        if (bundle_version(u->version)<bundle_version(owner.version)) return UP_OLDER;
        u->trust=CONFIRMED;
    }
    if (!strncmp(u->id,"peka.",5)) {
        if (strncmp(u->url,PEK_SITE "/",sizeof(PEK_SITE)) ||
            (!u->local && strcmp(u->key,PEK_PUBLIC_KEY))) return UP_PUBLISHER;
        if (!u->local) u->trust=OFFICIAL;
    }
    return 0;
}

typedef struct {
    char folder[FS_NAMES],entry[FS_NAMES],id[APP_ID],version[12],url[APP_URL];
} Installed;

static Installed *programs;
static int count=-1,capacity;

/* Не открываем каждый package.app заново для каждой строки сетевого каталога */
static int scan(void) {
    int next=0,n=0;
    d2_dirent e;
    while ((next=d2_next("C:/apps",next,&e))>0) {
        if (e.type!=FS_DIR) continue;
        char path[80];
        snprintf(path,sizeof(path),"C:/apps/%s",e.name);
        Bundle a;
        if (bundle_read(&a,path)) continue;
        if (n==capacity) {
            Installed *p=realloc(programs,(capacity+16)*sizeof(*p));
            if (!p) return -12;
            programs=p;
            capacity+=16;
        }
        Installed *p=programs+n++;
        strcpy(p->folder,e.name);
        strcpy(p->id,a.id);
        strcpy(p->version,a.version);
        strcpy(p->url,a.url);
        strcpy(p->entry,a.entry);
    }
    if (next<0) return next;
    count=n;
    return 0;
}

static int occupied(const char *folder) {
    char path[80];
    struct stat s;
    snprintf(path,sizeof(path),"C:/apps/%s",folder);
    return !stat(path,&s) || errno!=ENOENT;
}

/* Идентификатор переживает переименование папки. Для пакета без id важна точка входа */
int app_installed(UpdateInfo *u) {
    if (count<0) {
        int rc=scan();
        if (rc) return rc;
    }
    u->current[0]=0;
    u->installed=0;
    const char *leaf=strrchr(u->id,'.');
    if (*u->id) strcpy(u->folder,leaf?leaf+1:u->id);
    else {
        strcpy(u->folder,u->entry);
        char *dot=strrchr(u->folder,'.');
        if (!dot || dot==u->folder) return UP_PACKAGE;
        *dot=0;
    }
    for (int i=0;i<count;i++) {
        Installed *app=programs+i;
        if (strcmp(u->id,app->id)) continue;
        if (!*u->id && (strcasecmp(u->folder,app->folder) || strcasecmp(u->entry,app->entry))) continue;
        if (u->installed) return UP_CONFLICT;
        if (!u->local && *app->url && strcmp(u->url,app->url)) return UP_PUBLISHER;
        strcpy(u->folder,app->folder);
        strcpy(u->current,app->version);
        u->installed=1;
    }
    if (!u->installed && (occupied(u->folder) || (!strcasecmp(u->folder,"dev") && strcmp(u->id,"peka.dev")))) {
        if (!*u->id || !strcmp(u->id,u->folder) || !strcmp(u->id,"peka.dev")) return UP_CONFLICT;
        strcpy(u->folder,u->id);
        if (occupied(u->folder)) return UP_CONFLICT;
    }
    return identify(u);
}

static int metadata(int fd,Bundle *app) {
    unsigned revision=0;
    int rc=d2_request(D2_IMAGE,fd,FS_LIMIT,D2_IMAGE_MOUNT,&revision,0,sizeof(revision));
    if (rc) return rc==FS_INVALID?UP_PACKAGE:rc;
    char text[APP_METADATA]="/package.app";
    int n=d2_request(D2_IMAGE,fd,0,D2_IMAGE_READ,text,sizeof("/package.app"),sizeof(text));
    if (n<=0 || n>=APP_METADATA || memchr(text,0,n)) return UP_PACKAGE;
    text[n]=0;
    if (bundle_parse(app,text)) return UP_PACKAGE;
    if (bundle_version(app->minimum)>bundle_version(PEK_VERSION)) return UP_MINIMUM;
    char head[64];
    snprintf(head,sizeof(head),"/%s",app->entry);
    n=d2_request(D2_IMAGE,fd,0,D2_IMAGE_READ,head,strlen(head)+1,sizeof(head));
    if (!bundle_program(app->entry,head,n)) return -8;
    return 0;
}

static int contents(int fd,UpdateInfo *u,char *dir,int depth,unsigned *files) {
    if (depth>16) return FS_LONG;
    unsigned len=strlen(dir);
    int next=0;
    for (;;) {
        union { char path[LINE]; d2_dirent entry; } item;
        strcpy(item.path,dir);
        next=d2_request(D2_IMAGE,fd,next,D2_IMAGE_NEXT,&item,len+1,sizeof(item.entry));
        if (next<=0) return next;
        d2_dirent *e=&item.entry;
        if (e->flags || len+strlen(e->name)+2>LINE) return UP_PACKAGE;
        strcpy(dir+len,e->name);
        int rc;
        if (e->type==FS_DIR) {
            strcat(dir,"/");
            rc=contents(fd,u,dir,depth+1,files);
        } else {
            strcpy(u->file,dir+1);
            rc=update_status(UP_FILE,++*files);
        }
        dir[len]=0;
        if (rc) return rc;
    }
}

static int commit(int fd,d2_drive *disk,UpdateInfo *u) {
    d2_drive current;
    if (d2_disk_info(C,&current) || current.generation!=disk->generation) return FS_CHANGED;
    AppInstall req={0};
    req.revision=current.revision;
    req.replace=u->installed;
    strcpy(req.name,u->folder);
    strcpy(req.entry,u->entry);
    strcpy(req.id,u->id);
    if (!u->local) {
        strcpy(req.publisher.key,u->key);
        strcpy(req.publisher.url,u->url);
        strcpy(req.publisher.version,u->version);
    }
    char old[12];
    strcpy(old,u->current);
    count=-1;
    int rc=app_installed(u);
    if (rc) return rc;
    if (req.replace!=(unsigned)u->installed || strcmp(req.name,u->folder) || strcmp(old,u->current)) return FS_CHANGED;
    count=-1;
    return d2_request(D2_IMAGE,fd,current.generation,D2_IMAGE_APP,&req,sizeof(req),0);
}

int app_apply(int fd,d2_drive *disk,UpdateInfo *u) {
    Bundle a;
    int rc=metadata(fd,&a);
    if (rc) return rc;
    if (strcmp(a.id,u->id) || strcmp(a.version,u->version) || strcmp(a.entry,u->entry) ||
        strcmp(a.url,u->url) || strcmp(a.author,u->author) || strcmp(a.title,u->title) ||
        strcmp(a.minimum,u->minimum)) return UP_PACKAGE;
    return commit(fd,disk,u);
}

static int local_file(int fd,UpdateInfo *u,d2_drive *disk) {
    Bundle a;
    int rc=metadata(fd,&a);
    if (rc) return rc;
    int size=lseek(fd,0,SEEK_END);
    if (size<0) return -errno;
    u->size=size;
    strcpy(u->id,a.id);
    strcpy(u->title,*a.title?a.title:a.entry);
    strcpy(u->version,a.version);
    strcpy(u->entry,a.entry);
    strcpy(u->url,a.url);
    strcpy(u->author,a.author);
    strcpy(u->minimum,a.minimum);
    rc=app_installed(u);
    if (rc) return rc;
    if (u->installed && *u->current) {
        int delta=bundle_version(a.version)-bundle_version(u->current);
        if (delta<=0) return delta<0?UP_OLDER:update_status(UP_CURRENT,0);
    }
    char dir[LINE]="/";
    unsigned files=0;
    rc=contents(fd,u,dir,0,&files);
    if (rc) return rc;
    u->file[0]=0;
    if (update_status(UP_AVAILABLE,files) || update_status(UP_INSTALL,0)) return UP_STOP;
    rc=commit(fd,disk,u);
    return rc?rc:update_status(UP_DONE,u->size);
}

int app_online(UpdateInfo *u,int accept) {
    d2_drive disk;
    int rc=target(&disk);
    if (rc) return rc;
    char key[65],version[24];
    strcpy(key,u->key);
    strcpy(version,u->version);
    rc=app_index(u);
    if (rc) return rc;
    if (*key && strcmp(key,u->key)) return UP_PUBLISHER;
    if (*version && strcmp(version,u->version)) return FS_CHANGED;
    rc=app_installed(u);
    if (rc) return rc;
    if (u->installed && *u->current) {
        int delta=bundle_version(u->version)-bundle_version(u->current);
        if (delta<=0) return delta<0?UP_OLDER:update_status(UP_CURRENT,0);
    }
    rc=app_download(&disk,accept && u->installed && u->trust!=UNCONFIRMED);
    return rc?rc:update_status(UP_DONE,u->size);
}

int app_command(UpdateInfo *u,char *args) {
    u->app=1;
    char installed[24];
    const char *version=installed_version(installed);
    if (version && !running_version_matches(version)) return UP_REBOOT;
    if (!strncmp(args,"--install ",10)) {
        char *name=args+10;
        int n=strlen(name);
        if (n>=2 && name[0]=='"' && name[n-1]=='"') { name[n-1]=0; name++; n-=2; }
        if (n>4 && !strcasecmp(name+n-4,".pek") && !strstr(name,"://")) {
            u->local=1;
            d2_drive disk;
            int rc=target(&disk);
            if (rc) return rc;
            int fd=open(name,O_RDONLY);
            if (fd<0) return -errno;
            strcpy(u->source,name);
            rc=local_file(fd,u,&disk);
            close(fd);
            return rc;
        }
        if (!bundle_id(name) && strncmp(name,"https://",8)) return UP_PACKAGE;
        if (name!=args+10) memmove(args+10,name,strlen(name)+1);
    }
    return catalog_command(u,args);
}

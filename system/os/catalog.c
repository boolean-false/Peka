/* Каталог Peka может ссылаться на авторов. Вложенные каталоги таких прав не получают */
#include "system.h"
#include "channel.h"
#include "commands.h"
#include "update.h"
#include "version.h"
#include <d2_crypto.h>
#include <pek_json.h>
#include <errno.h>
#include <sys/stat.h>

enum { SOURCES=32, ENTRIES=48, LIMIT=96+16384 };
typedef struct {
    char name[48],url[APP_URL],key[65],single[APP_ID];
    int kind;
} Source;

typedef struct {
    char id[APP_ID],version[12],url[APP_URL],key[65];
} Choice;

static Source sources[SOURCES],personal[SOURCES];
static int total,locals;
static char raw[LIMIT+1],text[LIMIT+1];
static pek_json nodes[1536];
static const pek_json *items[ENTRIES];
static int entries;
static d2_drive disk;

static int saved(void) {
    if (d2_disk_info(C,&disk) || !disk.mounted || !disk.boot) return UP_DISK;
    const char *path="C:/sys/sources.dat";
    struct stat s;
    if (stat(path,&s)) return errno==ENOENT?0:-errno;
    if ((s.st_mode&0222) || (unsigned)s.st_size>sizeof(personal) || s.st_size%sizeof(Source)) return UP_DATA;
    FILE *f=fopen(path,"rb");
    if (!f) return -errno;
    locals=fread(personal,sizeof(Source),SOURCES,f);
    fclose(f);
    if (locals*sizeof(Source)!=(unsigned)s.st_size) return FS_IO;
    for (int i=0;i<locals;i++) {
        Source *p=personal+i;
        if (p->name[47] || p->url[APP_URL-1] || p->key[64] || p->single[APP_ID-1] ||
            (p->kind && p->kind!=PERSONAL) || !bundle_url(p->url) || strlen(p->key)!=64) return UP_DATA;
    }
    return 0;
}

static int remember(Source *s,int add) {
    int pos=0;
    while (pos<locals && strcmp(personal[pos].url,s->url)) pos++;
    if (pos==SOURCES) return UP_SOURCES;
    if (!add && s->kind==PERSONAL && pos<locals) {
        personal[pos]=personal[--locals];
    } else {
        if (pos==locals) locals++;
        personal[pos]=*s;
        personal[pos].kind=add?PERSONAL:0;
    }
    return d2_request(D2_IMAGE,disk.generation,disk.revision,D2_IMAGE_SOURCES,
                      personal,locals*sizeof(Source),0);
}

static int known(const char *url) {
    for (int i=0;i<total;i++) if (!strcmp(sources[i].url,url)) return i;
    return -1;
}

static void reset(UpdateInfo *u,const Source *s) {
    memset(u,0,sizeof(*u));
    u->app=1;
    strcpy(u->url,s->url);
    strcpy(u->source,s->url);
    strcpy(u->author,s->name);
    strcpy(u->key,s->key);
    u->trust=s->kind;
}

static int cache_file(char *path,const char *url) {
    unsigned char hash[32];
    if (d2_sha256(url,strlen(url),hash)) return UP_CRYPTO;
    strcpy(path,"C:/temp/");
    for (int i=0;i<16;i++) snprintf(path+8+i*2,3,"%02x",(unsigned)hash[i]);
    strcat(path,".cat");
    return 0;
}

static int cached(const char *path) {
    FILE *f=fopen(path,"rb");
    if (!f) return -errno;
    int n=fread(raw,1,sizeof(raw),f);
    int err=ferror(f);
    fclose(f);
    return err?FS_IO:n>LIMIT?UP_DATA:n;
}

static int store(const char *path,int n) {
    FILE *f=fopen(path,"wb");
    if (!f) return -errno;
    int count=fwrite(raw,1,n,f);
    int rc=fclose(f);
    return rc || count!=n?FS_IO:0;
}

static int read_entry(UpdateInfo *u,const Source *s,const pek_json *app) {
    const char *channel=pek_text(app,"channel"),*id=pek_text(app,"id");
    const char *version=pek_text(app,"version"),*minimum=pek_text(app,"requires");
    if (!bundle_id(id) || !bundle_id(channel) || bundle_version(version)<0 ||
        bundle_version(minimum)<0 || (!strncmp(id,"peka.",5) && s->kind!=OFFICIAL)) return UP_DATA;
    u->size=pek_count(app,"size");
    if (u->size<FS_FIRST*512 || u->size>16*1024*1024 || u->size%512 ||
        !update_field(u->title,sizeof(u->title),pek_text(app,"title")) || !*u->title ||
        !update_field(u->description,sizeof(u->description),pek_text(app,"description")) ||
        !update_field(u->icon,sizeof(u->icon),pek_text(app,"icon")) ||
        !update_field(u->notes,sizeof(u->notes),pek_text(app,"notes"))) return UP_DATA;
    strcpy(u->id,id);
    strcpy(u->version,version);
    strcpy(u->minimum,minimum);
    if (snprintf(u->url,APP_URL,"%s/%s",s->url,channel)>=APP_URL) return FS_LONG;
    return 0;
}

static int parse(UpdateInfo *u,Source *s,int n) {
    if (n<=96 || n>LIMIT) return UP_SIGNATURE;
    memcpy(text,raw,n);
    text[n]=0;
    entries=0;
    if (s->single[0]) {
        if (strcmp(s->single,"*")) strcpy(u->id,s->single);
        int rc=index_data(u,text,n);
        if (rc) return rc;
        if (*s->key && strcmp(u->key,s->key)) return UP_PUBLISHER;
        if (!*s->name && !update_field(s->name,sizeof(s->name),*u->author?u->author:u->title)) return UP_DATA;
        strcpy(s->single,u->id);
        entries=1;
        return 0;
    }
    if (d2_ed25519_verify(text,text+96,n-96,text+32)!=1) return UP_SIGNATURE;
    if (update_key(u,(unsigned char *)text)) return UP_CRYPTO;
    if (s->key[0] && strcmp(s->key,u->key)) return UP_PUBLISHER;
    if (memchr(text+96,0,n-96) || !pek_parse(text+96,nodes,1536) ||
        pek_count(nodes,"format")!=1 || strcmp(pek_text(nodes,"product"),"catalog") ||
        strcmp(pek_text(nodes,"url"),s->url)) return UP_DATA;
    const char *name=pek_text(nodes,"name");
    if (!*name || (!*s->name && !update_field(s->name,sizeof(s->name),name))) return UP_DATA;
    const pek_json *apps=pek_get(nodes,"apps");
    if (!apps || apps->type!='[') return UP_DATA;
    for (const pek_json *p=apps+1;p<apps->after;p=p->after) {
        if (entries==ENTRIES || read_entry(u,s,p)) return UP_DATA;
        for (int j=0;j<entries;j++)
            if (!strcmp(pek_text(items[j],"id"),u->id) ||
                !strcmp(pek_text(items[j],"channel"),pek_text(p,"channel"))) return UP_DATA;
        items[entries++]=p;
    }
    return 0;
}

static int community(void) {
    const pek_json *list=pek_get(nodes,"sources");
    if (!list) return 0;
    if (list->type!='[') return UP_DATA;
    for (const pek_json *p=list+1;p<list->after;p=p->after) {
        const char *url=pek_text(p,"url"),*key=pek_text(p,"key"),*id=pek_text(p,"app");
        if (!bundle_url(url) || strlen(key)!=64 || (*id && !bundle_id(id))) return UP_DATA;
        int local=0;
        for (int i=0;i<locals;i++) if (!strcmp(personal[i].url,url)) local=1;
        if (local || known(url)>=0) continue;
        if (total==SOURCES) return UP_SOURCES;
        Source *s=sources+total;
        if (!update_field(s->name,sizeof(s->name),pek_text(p,"name")) || !*s->name) return UP_DATA;
        strcpy(s->url,url);
        strcpy(s->key,key);
        strcpy(s->single,id);
        s->kind=COMMUNITY;
        total++;
    }
    return 0;
}

static int load(UpdateInfo *u,Source *s,int online,int adding,char *warning) {
    reset(u,s);
    char path[64];
    int rc=cache_file(path,s->url);
    if (rc) return rc;
    if (online) {
        int n=s->single[0]?read_index(u,raw,LIMIT):fetch_catalog(u,raw,LIMIT);
        if (n==UP_STOP) return n;
        if (n>=0) {
            rc=parse(u,s,n);
            if (rc) return rc;
            if (adding) {
                strcpy(s->key,u->key);
                strcpy(u->author,s->name);
                strcpy(u->url,s->url);
                if (update_status(UP_TRUST,entries)) return UP_STOP;
                rc=remember(s,1);
                if (rc) return rc;
            }
            rc=store(path,n);
            if (rc) strcpy(warning,"Не удалось сохранить каталог на диск");
            return 0;
        }
        if (adding) return n;
        snprintf(warning,160,"%s",*u->reason?u->reason:update_error(n));
        reset(u,s);
    }
    int n=cached(path);
    return n<0?n:parse(u,s,n);
}

static int newer(const UpdateInfo *u) {
    return u->installed && bundle_version(u->version)>bundle_version(u->current);
}

static void choose(Choice *item,const UpdateInfo *u) {
    strcpy(item->id,u->id);
    strcpy(item->version,u->version);
    strcpy(item->url,u->url);
    strcpy(item->key,u->key);
}

static int selected(UpdateInfo *u,const Choice *item,int accept) {
    memset(u,0,sizeof(*u));
    u->app=1;
    u->trust=CONFIRMED;
    strcpy(u->id,item->id);
    strcpy(u->version,item->version);
    strcpy(u->url,item->url);
    strcpy(u->key,item->key);
    return app_online(u,accept);
}

static int read_sources(void) {
    int rc=saved();
    if (rc) return rc;
    Source *root=sources;
    strcpy(root->url,PEK_SITE);
    strcpy(root->key,PEK_PUBLIC_KEY);
    strcpy(root->name,"Peka");
    root->kind=OFFICIAL;
    total=1;
    for (int i=0;i<locals;i++) if (personal[i].kind) {
        if (total==SOURCES) return UP_SOURCES;
        sources[total++]=personal[i];
    }
    return 0;
}

static int add_source(UpdateInfo *u,const char *address,int direct,int single) {
    int rc;
    Source proposed={0};
    if (direct || single) strcpy(proposed.single,"*");
    int existing=known(address);
    if (existing>=0) {
        Source *s=sources+existing;
        if (!direct || !*s->single) return FS_EXISTS;
        reset(u,s);
        strcpy(u->id,s->single);
        return app_online(u,0);
    }
    if (total==SOURCES) return UP_SOURCES;
    strcpy(proposed.url,address);
    proposed.kind=PERSONAL;
    char warning[160]={0};
    rc=load(u,&proposed,1,1,warning);
    if (rc) return rc;
    if (direct) return app_online(u,0);
    strcpy(u->reason,warning);
    return update_status(UP_SAVED,entries);
}

static int report_source(UpdateInfo *u,const Source *s,int rc,int online,const char *warning) {
    UpdateInfo item=*u;
    reset(u,s);
    if (!rc) strcpy(u->fingerprint,item.fingerprint);
    if (rc && (online || rc!=FS_MISSING)) strcpy(u->reason,update_error(rc));
    else strcpy(u->reason,warning);
    int stop=update_status(UP_SOURCE,rc?0:entries);
    *u=item;
    return stop?UP_STOP:0;
}

int catalog_command(UpdateInfo *u,char *args) {
    int rc=read_sources();
    if (rc) return rc;
    int adding=!strncmp(args,"--add ",6),removing=!strncmp(args,"--remove ",9);
    int listing=!strcmp(args,"--sources"),check=!strcmp(args,"--apps"),all=!strcmp(args,"--all");
    int pick=!strncmp(args,"--pick ",7),install=!strncmp(args,"--install ",10);
    int online=!strcmp(args,"--catalog") || check || all || install;
    int find=pick || install || (bundle_id(args) && strncmp(args,"--",2));
    char *id=args,*address="",*version="";
    int direct=install && !strncmp(args+10,"https://",8);
    if (adding || removing || direct) {
        address=args+(adding?6:direct?10:9);
        int n=strlen(address);
        int single=n>10 && !strcmp(address+n-10,"/index.bin");
        if (single) address[n-=10]=0;
        else if (n>12 && !strcmp(address+n-12,"/catalog.bin")) address[n-=12]=0;
        if (!bundle_url(address)) return FS_INVALID;
        if (address[n-1]=='/') address[--n]=0;
        if (adding || direct) return add_source(u,address,direct,single);
    } else if (pick) {
        char *p=args+7;
        id=shell_token(&p);
        version=shell_token(&p);
        address=shell_token(&p);
        if (!bundle_id(id) || bundle_version(version)<0 || !bundle_url(address) || *p) return FS_INVALID;
    } else if (install) id=args+10;
    else if (find) online=1;
    else if (!online && !listing && strcmp(args,"--cache")) return UP_ID;
    /* Короткое имя ищем среди официальных пакетов до обхода остальных каталогов */
    char official[APP_ID]={0};
    if (find && !pick && !strchr(id,'.') && strlen(id)+5<sizeof(official))
        snprintf(official,sizeof(official),"peka.%s",id);

    int found=0,displayed=0,errors=0;
    Choice choice={0};
    char failure[160]={0};
    for (int i=0;i<total;i++) {
        Source *s=sources+i;
        if (removing && !strcmp(s->url,address)) {
            if (!i) return FS_RO;
            reset(u,s);
            u->local=2;
            if (update_status(UP_TRUST,0)) return UP_STOP;
            rc=remember(s,0);
            return rc?rc:update_status(UP_SAVED,0);
        }
        char warning[160]={0};
        rc=load(u,s,online,0,warning);
        if (rc==UP_STOP) return rc;
        if (!rc && !i) rc=community();
        if (removing) continue;
        if (rc || warning[0]) {
            if (online || rc!=FS_MISSING) {
                errors++;
                if (!*failure) snprintf(failure,sizeof(failure),"%s",*warning?warning:update_error(rc));
            }
        }
        if (!find && !check && !all) {
            if (report_source(u,s,rc,online,warning)) return UP_STOP;
        }
        if (listing || rc) continue;
        for (int j=0;j<entries;j++) {
            if (!s->single[0]) {
                reset(u,s);
                rc=read_entry(u,s,items[j]);
                if (rc) return rc;
            }
            if (pick && (strcmp(u->id,id) || strcmp(u->url,address))) continue;
            rc=app_installed(u);
            if (rc) snprintf(u->reason,sizeof(u->reason),"%s",update_error(rc));
            else if (bundle_version(u->minimum)>bundle_version(PEK_VERSION)) strcpy(u->reason,update_error(UP_MINIMUM));
            if (find) {
                if (pick) {
                    if (strcmp(u->version,version)) return FS_CHANGED;
                } else if (strcmp(u->id,id) && (i || strcmp(u->id,official))) continue;
                if (rc) return rc;
                if (!pick && !install && !u->installed) continue;
                if (!i && !strcmp(u->id,official)) {
                    choose(&choice,u);
                    return selected(u,&choice,0);
                }
                if (found++) return UP_CONFLICT;
                choose(&choice,u);
            } else if (all) {
                if (rc || !newer(u) || *u->reason) continue;
                rc=app_online(u,0);
                if (rc) return rc;
                displayed++;
            } else if (!check || newer(u)) {
                if (update_status(UP_ITEM,displayed++)) return UP_STOP;
            }
        }
    }
    if (removing) return UP_OFFLINE;
    if (find && found) return selected(u,&choice,0);
    reset(u,sources);
    strcpy(u->reason,failure);
    if (find) return errors?UP_OFFLINE:UP_ID;
    u->size=errors;
    return update_status(UP_LIST,displayed);
}

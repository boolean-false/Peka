/* Личные параметры читаются при открытии или изменении, без фонового опроса диска */
#include "ui.h"
#include <sys/stat.h>

static int load(const char *path,char *data,unsigned cap) {
    strcpy(data,path);
    int rc=d2_request(D2_DOCUMENT,0,0,0,data,strlen(path)+1,cap-1);
    data[rc<0?0:rc]=0;
    return rc;
}

int ini_load(const char *path,void (*pair)(const char *,const char *)) {
    char data[4096];
    int rc=load(path,data,sizeof(data));
    if (rc<0) return rc;
    for (char *p=data;p && *p;) {
        char *end=strchr(p,'\n');
        if (end) *end++=0;
        char *cr=strchr(p,'\r');
        if (cr) *cr=0;
        char *split=strchr(p,'=');
        if (*p!=';' && *p!='#' && split && split!=p) {
            *split++=0;
            if (split[0] && split[1]==':')
                for (char *s=split;*s;s++) if (*s=='\\') *s='/';
            if (strlen(p)<FS_NAMES && strlen(split)<LINE) pair(p,split);
        }
        p=end;
    }
    return 0;
}

/* Одно сохранение на файл. Оставляем комментарии и незнакомые ключи владельцу профиля */
int ini_merge(const char *path,const char *const *keys,const char *const *values,int count) {
    if (!system_drive) return FS_RO;
    int err=ensure_dir(path,0);
    if (err) return err;
    char data[4096];
    int rc=load(path,data,sizeof(data));
    if (rc<0 && rc!=FS_MISSING) return rc;
    if (rc>0 && (int)strlen(data)!=rc) return FS_INVALID;
    char *out=data;
    for (char *p=data;p && *p;) {
        char *end=strchr(p,'\n');
        end=end?end+1:p+strlen(p);
        int keep=1;
        for (int i=0;i<count && keep;i++) {
            int n=strlen(keys[i]);
            if (n<end-p && !strncasecmp(p,keys[i],n) && p[n]=='=') keep=0;
        }
        if (keep) {
            memmove(out,p,end-p);
            out+=end-p;
        }
        p=end;
    }
    int size=out-data;
    for (int i=0;i<count;i++) {
        const char *key=keys[i],*value=values[i];
        if (!*key || strchr(key,'=') || strchr(key,'\n') || strchr(key,'\r') ||
            strchr(value,'\n') || strchr(value,'\r')) return FS_INVALID;
        int added=snprintf(data+size,sizeof(data)-size,"%s%s=%s\n",
                           size && data[size-1]!='\n'?"\n":"",key,value);
        if (added<0 || added>=(int)sizeof(data)-size) return FS_LONG;
        size+=added;
    }
    return d2_request(D2_SAVE,0,0,0,data,size,0);
}

int ini_update(const char *path,const char *key,const char *value) {
    return ini_merge(path,&key,&value,1);
}

static const char associations[]="C:/home/config/associations.ini";
static char extension[FS_NAMES],choice[LINE],fallback[LINE];

static void handler(const char *key,const char *value) {
    if (!strcasecmp(key,extension)) strcpy(choice,value);
    if (!strcmp(key,"*")) strcpy(fallback,value);
}

static const char *suffix(const char *path) {
    const char *dot=strrchr(leaf(path),'.');
    return dot && dot[1]?dot+1:"";
}

int remember_handler(const char *path,const char *program) {
    if (!*suffix(path) || strchr(program,'|')) return FS_INVALID;
    return ini_update(associations,suffix(path),program);
}

static int applications(const char *path,char list[][LINE],int capacity,int edit) {
    if (snprintf(extension,sizeof(extension),"%s%s",edit?"edit.":"",suffix(path))>=(int)sizeof(extension)) return 0;
    char stock[LINE],selected[LINE];
    *fallback=*choice=0;
    ini_load(system_drive?"C:/sys/open.ini":"A:/sys/open.ini",handler);
    strcpy(stock,*choice?choice:fallback);
    *choice=0;
    if (system_drive) ini_load(associations,handler);
    strcpy(selected,choice);
    int count=0;
    for (int i=0;i<2;i++) {
        for (char *value=i?stock:selected;value && *value && count<capacity;) {
            char *end=strchr(value,'|');
            if (end) *end++=0;
            if (!system_drive && value[0]=='C' && value[1]==':') value[0]='A';
            struct stat s;
            if ((has_extension(value,"d2") || d2_lua_path(value)) && !stat(value,&s) && !(s.st_mode&0040000)) {
                int duplicate=0;
                for (int j=0;j<count;j++) if (!strcasecmp(list[j],value)) duplicate=1;
                if (!duplicate) strcpy(list[count++],value);
            }
            value=end;
        }
    }
    return count;
}

int handlers(const char *path,char list[][LINE],int capacity) {
    return applications(path,list,capacity,0);
}

void open_editor(const char *path) {
    char program[1][LINE];
    if (applications(path,program,1,1)) execute(program[0],path,0,0);
    else open_with(path);
}

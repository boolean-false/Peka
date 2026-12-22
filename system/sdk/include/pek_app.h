#ifndef PEK_APP_H
#define PEK_APP_H

#include <d2_os.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Программа может запускаться из другой рабочей папки или с дискеты */
static inline const char *pek_leaf(const char *path) {
    const char *name=path;
    for (;*path;path++) if (*path=='/' || *path=='\\') name=path+1;
    return name;
}

static inline int pek_path(char out[256],const char *name) {
    if (!name || !*name) return -22;
    if (name[1]==':' && (name[2]=='\\' || name[2]=='/')) {
        if (strlen(name)>=256) return -36;
        strcpy(out,name);
    } else {
        char cwd[256];
        int rc=d2_getcwd(cwd,sizeof(cwd));
        if (rc<0) return rc;
        if (name[1]==':') {
            if ((name[0]|32)!=(cwd[0]|32)) { cwd[0]=name[0]; cwd[3]=0; }
            name+=2;
        }
        int root=*name=='/' || *name=='\\';
        if (root) cwd[2]=0;
        if (snprintf(out,256,"%s%s%s",cwd,root || strlen(cwd)<=3?"":"/",name)>=256) return -36;
    }
    for (char *p=out;*p;p++) if (*p=='\\') *p='/';
    return 0;
}

static inline int pek_resource_at(char out[256],const char *program,const char *relative) {
    unsigned prefix=pek_leaf(program)-program;
    if (!prefix || !*relative || *relative=='/' || *relative=='\\' || strchr(relative,':')) return -22;
    if (prefix+strlen(relative)>=256) return -36;
    memcpy(out,program,prefix);
    strcpy(out+prefix,relative);
    for (char *p=out;*p;p++) if (*p=='\\') *p='/';
    return 0;
}

static inline int pek_resource(char out[256],const char *relative) {
    char program[256];
    int rc=d2_program_path(program,sizeof(program));
    return rc<0?rc:pek_resource_at(out,program,relative);
}

/* Данные принадлежат игроку. Каталог создаётся только при записи */
static inline int pek_profile(char out[256],const char *id,const char *name,int create) {
    if (!*id || !*name || pek_leaf(id)!=id || pek_leaf(name)!=name || strchr(id,':') || strchr(name,':') ||
        !strcmp(id,".") || !strcmp(id,"..") || !strcmp(name,".") || !strcmp(name,"..")) return -22;
    strcpy(out,"C:/home/config");
    for (int i=0;i<2;i++) {
        if (create) {
            int rc=d2_request(D2_MKDIR,0,0,0,out,strlen(out)+1,0);
            if (rc && rc!=-17) return rc;
        }
        const char *part=i?name:id;
        if (strlen(out)+strlen(part)+1>=256) return -36;
        strcat(out,"/");
        strcat(out,part);
    }
    return 0;
}

static inline int pek_argument(char out[256]) {
    int n=d2_arguments(out,256);
    if (n<0) return n;
    if (n>1 && out[0]=='"' && out[n-1]=='"') {
        out[n-1]=0;
        memmove(out,out+1,n-1);
        n-=2;
    }
    return n;
}

/* Из консоли в оконную среду. Первая строка - путь к D2, вторая - аргументы.
   Уже открытому окну достаточно desk_launch, вторая оболочка ему не нужна */
static inline int pek_window_session(const char *program,const char *args) {
    char request[256];
    if (!program || !*program || strchr(program,'\n') || strchr(program,'\r')) return -22;
    if (snprintf(request,sizeof(request),"%s\n%s",program,args?args:"")>=256) return -36;
    const char *manager=getenv("DESKTOP");
    if (!manager || !*manager)
        manager=d2_request(D2_BOOT_DRIVE,0,0,0,NULL,0,0)?"C:/bin/desk.d2":"A:/bin/desk.d2";
    return d2_exec(manager,request,0);
}
#endif

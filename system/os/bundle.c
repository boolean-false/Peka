#include "system.h"
#include "bundle.h"
#include <errno.h>

int bundle_version(const char *v) {
    int value=0;
    for (int i=0;i<3;i++) {
        if (i && *v++!='.') return -1;
        if (*v<'0' || *v>'9') return -1;
        if (*v=='0' && v[1]>='0' && v[1]<='9') return -1;
        int n=0;
        while (*v>='0' && *v<='9') {
            n=n*10+(*v++-'0');
            if (n>999) return -1;
        }
        value=value*1000+n;
    }
    return *v?-1:value;
}

int bundle_id(const char *id) {
    if (!*id || strlen(id)>=APP_ID) return 0;
    int start=1;
    for (;*id;id++) {
        char c=*id;
        if ((c>='a' && c<='z') || (c>='0' && c<='9')) start=0;
        else if (start) return 0;
        else if (c=='.') start=1;
        else if (c!='-' && c!='_') return 0;
    }
    return !start;
}

int bundle_url(const char *url) {
    if (strncmp(url,"https://",8) || strlen(url)>=APP_URL) return 0;
    const char *host=url+8,*p=host;
    if (strstr(host,"..") || strstr(host,"//")) return 0;
    while (*p && *p!='/' && *p!=':') {
        unsigned c=(unsigned char)*p++;
        if (!(c>='a' && c<='z') && !(c>='A' && c<='Z') &&
            !(c>='0' && c<='9') && c!='-' && c!='.') return 0;
    }
    if (p==host || host[0]=='.' || p[-1]=='.') return 0;
    if (*p==':') {
        unsigned port=0;
        p++;
        while (*p>='0' && *p<='9') {
            port=port*10+(*p++-'0');
            if (port>65535) return 0;
        }
        if (!port || (*p && *p!='/')) return 0;
    }
    for (;*p;p++) {
        unsigned c=(unsigned char)*p;
        if (!(c>='a' && c<='z') && !(c>='A' && c<='Z') &&
            !(c>='0' && c<='9') && !strchr("-._/~",c)) return 0;
    }
    return 1;
}

static int file(const char *name,const char *suffix) {
    int n=strlen(name),m=strlen(suffix);
    for (const char *p=name;*p;p++) if (strchr("/\\:*?\"<>|",*p)) return 0;
    return n>m && !strcasecmp(name+n-m,suffix);
}

int bundle_program(const char *entry,const char *head,int n) {
    if (file(entry,".lua")) return n>0 && head[0]!=27 && !memchr(head,0,n);
    return n>=17 && !memcmp(head,"D2IR",4);
}

int bundle_parse(Bundle *app,char *text) {
    memset(app,0,sizeof(*app));
    if (strncmp(text,"entry=",6)) return FS_INVALID;
    char *fields[]={app->entry,app->title,app->icon,app->id,app->version,app->author,app->minimum,app->url};
    static const char *names[]={"entry","title","icon","id","version","author","requires","update"};
    static const unsigned sizes[]={48,48,48,APP_ID,12,64,12,APP_URL};
    int used=0;
    for (char *s=text;s && *s;) {
        char *end=strchr(s,'\n');
        if (end) *end++=0;
        int n=strlen(s);
        if (n && s[n-1]=='\r') s[--n]=0;
        if (!*s) { s=end; continue; }
        char *data=strchr(s,'=');
        if (!data) return FS_INVALID;
        *data++=0;
        unsigned i=0;
        while (i<8 && strcmp(s,names[i])) i++;
        if (i==8 || (used&(1<<i))) return FS_INVALID;
        used|=1<<i;
        if (i==6) {
            if (strncmp(data,"pekos>=",7)) return FS_INVALID;
            data+=7;
        }
        if (strlen(data)>=sizes[i]) return FS_LONG;
        for (char *p=data;*p;p++) if ((unsigned char)*p<32) return FS_INVALID;
        strcpy(fields[i],data);
        s=end;
    }
    if ((!file(app->entry,".d2") && !file(app->entry,".lua")) || (*app->icon && !file(app->icon,".bmp")) ||
        (*app->id && !bundle_id(app->id)) ||
        (*app->version && bundle_version(app->version)<0) ||
        (*app->minimum && bundle_version(app->minimum)<0)) return FS_INVALID;
    if (*app->url) {
        if (!*app->id || !*app->version || !bundle_url(app->url)) return FS_INVALID;
        int n=strlen(app->url);
        if (app->url[n-1]=='/') app->url[n-1]=0;
    }
    return 0;
}

int bundle_read(Bundle *app,const char *folder) {
    char path[LINE],text[APP_METADATA];
    if (snprintf(path,sizeof(path),"%s/package.app",folder)>=LINE) return FS_LONG;
    FILE *f=fopen(path,"rb");
    if (!f) return -errno;
    unsigned n=fread(text,1,sizeof(text),f);
    int err=ferror(f);
    fclose(f);
    if (err) return FS_IO;
    if (n==sizeof(text) || memchr(text,0,n)) return FS_INVALID;
    text[n]=0;
    return bundle_parse(app,text);
}

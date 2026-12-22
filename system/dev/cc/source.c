/* Препроцессор пишет в память. На HDD нет ни временного файла, ни записи на каждый токен */
#include "source.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

static void check(int ok) {
    if (!ok) {
        fprintf(stderr,"CC: слишком большой исходник или мало памяти\n");
        exit(1);
    }
}

char *cc_copy(const char *p,size_t n) {
    char *s=malloc(n+1);
    check(s!=NULL);
    memcpy(s,p,n);
    s[n]=0;
    return s;
}

const char *cc_basename(const char *file) {
    const char *name=strrchr(file,'/');
    return name?name+1:file;
}

char *cc_directory(const char *file) {
    const char *end=cc_basename(file);
    return end==file?cc_copy(".",1):cc_copy(file,end-file);
}

char *cc_path(const char *dir,const char *name) {
    size_t n=strlen(dir)+strlen(name)+4;
    char *path=malloc(n),*t=path;
    check(path!=NULL);
    if (*name=='/' || (*name && name[1]==':')) snprintf(path,n,"%s",name);
    else snprintf(path,n,"%s/%s",dir,name);
    char *s=path;
    if (s[0] && s[1]==':') { s+=2; t+=2; }
    if (*s=='/') { *t++='/'; s++; }
    char *root=t;
    while (*s) {
        while (*s=='/') s++;
        if (!*s) break;
        char *p=s;
        while (*s && *s!='/') s++;
        if (s-p==1 && *p=='.') continue;
        if (s-p==2 && p[0]=='.' && p[1]=='.') {
            if (t>root) {
                t--;
                while (t>root && t[-1]!='/') t--;
                continue;
            }
            if (root>path && root[-1]=='/' && root==path+1) continue;
        }
        int up=s-p==2 && p[0]=='.' && p[1]=='.';
        while (p<s) *t++=*p++;
        if (*s) s++;
        *t++='/';
        if (up) root=t;
    }
    if (t>root) t--;
    *t=0;
    return path;
}

Source *cc_input(char *data,size_t n) {
    Source *s=calloc(1,sizeof(Source));
    check(s!=NULL);
    s->data=data;
    s->size=n;
    return s;
}

Source *cc_open(const char *file) {
    FILE *f=fopen(file,"rb");
    if (!f) return NULL;
    check(!fseek(f,0,SEEK_END));
    long len=ftell(f);
    check(len>=0 && len<=4*1024*1024 && !fseek(f,0,SEEK_SET));
    char *b=malloc(len+1);
    check(b && fread(b,1,len,f)==(size_t)len);
    b[len]=0;
    fclose(f);
    Source *s=cc_input(b,len);
    if (len>=3 && !memcmp(b,"\xef\xbb\xbf",3)) s->pos=3;
    return s;
}

void cc_write(Source *s,const char *p,size_t n) {
    check(n<=4*1024*1024 && s->size+n<=4*1024*1024);
    if (s->size+n>=s->cap) {
        size_t cap=s->cap?s->cap:256;
        while (cap<=s->size+n) cap*=2;
        s->data=realloc(s->data,cap);
        check(s->data!=NULL);
        s->cap=cap;
    }
    memcpy(s->data+s->size,p,n);
    s->size+=n;
    s->data[s->size]=0;
}

void cc_printf(Source *s,const char *format,...) {
    if (!strcmp(format,"\n")) { cc_write(s,"\n",1); return; }
    char line[512];
    va_list ap;
    va_start(ap,format);
    int len=vsnprintf(line,sizeof(line),format,ap);
    va_end(ap);
    check(len>=0);
    if ((unsigned)len<sizeof(line)) { cc_write(s,line,len); return; }
    char *buf=malloc(len+1);
    check(buf!=NULL);
    va_start(ap,format);
    vsnprintf(buf,len+1,format,ap);
    va_end(ap);
    cc_write(s,buf,len);
    free(buf);
}

int cc_line(char **out,size_t *capacity,Source *s) {
    if (s->pos>=s->size) return -1;
    char *p=s->data+s->pos,*end=memchr(p,'\n',s->size-s->pos);
    size_t n=end?(size_t)(end+1-p):s->size-s->pos;
    if (!*out || *capacity<=n) {
        *out=realloc(*out,n+1);
        check(*out!=NULL);
        *capacity=n+1;
    }
    memcpy(*out,p,n);
    (*out)[n]=0;
    s->pos+=n;
    return (int)n;
}

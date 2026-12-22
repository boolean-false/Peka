/* Один протокол диагностики для текстового редактора и рабочего стола */
#include "system.h"
#include <d2_build.h>

static void diagnostic(d2_build *r,const char *path,char *msg) {
    if (!*msg || r->line || strstr(msg,"warning:")) return;
    if (!*r->message) snprintf(r->message,sizeof(r->message),"%s",msg);
    unsigned n=strlen(path);
    if (strlen(msg)<=n || msg[n]!='(') return;
    char *at=msg+n;
    char *end;
    int line=strtol(at+1,&end,10);
    if (line<=0 || strncmp(end,"):",2)) return;
    *at=0;
    for (char *s=msg;*s;s++) if (*s=='\\') *s='/';
    if (strcasecmp(path,msg)) return;
    end+=2;
    while (*end==' ') end++;
    char *word=strstr(end,"' undeclared");
    if (word && (*end==96 || *end==39)) {
        *word=0;
        snprintf(r->message,sizeof(r->message),"Не объявлено имя %s",end+1);
    } else if (!strcmp(end,"unexpected token") || strstr(end,"unexpected symbol"))
        strcpy(r->message,"Неожиданный символ");
    else if (!strcmp(end,"ident expected")) strcpy(r->message,"Ожидалось имя");
    else if (!strcmp(end,"statement expected")) strcpy(r->message,"Ожидался оператор");
    else if (strstr(end,"' expected") && (*end==96 || *end==39)) {
        *strstr(end,"' expected")=0;
        snprintf(r->message,sizeof(r->message),"Пропущен знак %s",end+1);
    } else snprintf(r->message,sizeof(r->message),"%s",end);
    r->line=line;
}

int build_file(const char *name,d2_build *r,void (*log)(const char *)) {
    memset(r,0,sizeof(*r));
    char path[LINE],args[LINE],line[2*LINE];
    if (!d2_source(name) || strchr(name,'"')) return FS_INVALID;
    if (strlen(name)>=LINE-2) return FS_LONG;
    strcpy(path,name);
    for (char *s=path;*s;s++) if (*s=='\\') *s='/';
    int lua=!strcasecmp(strrchr(path,'.'),".lua");
    const char *tool=lua?"C:/APPS/DEV/BIN/LUA.D2":"C:/APPS/DEV/BIN/CC.D2";
    strcpy(r->output,path);
    strcpy(strrchr(r->output,'.'),".d2");
    if (snprintf(args,LINE,"\"%s\" -o \"%s\"",path,r->output)>=LINE) return FS_LONG;
    snprintf(line,sizeof(line),"%s %s\n",lua?"lua":"cc",args);
    log(line);
    char *buf=malloc(D2_CALL_MAX+1);
    if (!buf) return -12;
    int n=d2_run(tool,args,D2_STREAM,buf,D2_CALL_MAX),pos=0;
    if (n==FS_MISSING) strcpy(r->message,"Установите Peka Dev");
    while (n>0) {
        buf[n]=0;
        log(buf);
        for (int i=0;i<n;i++) {
            if (buf[i]=='\n') {
                line[pos]=0;
                diagnostic(r,path,line);
                pos=0;
            } else if (buf[i]!='\r' && pos<(int)sizeof(line)-1) line[pos++]=buf[i];
        }
        n=d2_request(D2_ANSWER,0,0,0,buf,0,D2_CALL_MAX);
    }
    if (pos) {
        line[pos]=0;
        diagnostic(r,path,line);
    }
    if (n==D2_ENDED) memcpy(&n,buf,sizeof(n));
    free(buf);
    if (!n) {
        r->line=0;
        snprintf(r->message,sizeof(r->message),"Собрано   %s",r->output);
    } else if (!*r->message) strcpy(r->message,n<0?problem(n):"Ошибка сборки");
    return n;
}

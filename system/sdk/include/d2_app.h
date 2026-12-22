#ifndef PEKA_APP_H
#define PEKA_APP_H
#include <stdio.h>
#include <string.h>

/* Необязательная запись в зарезервированной странице d2cc, без новых прав для программы */
enum { D2_CONSOLE, D2_WINDOW, D2_FULLSCREEN, D2_TOOL };
enum { D2_APP_PROGRAM,D2_APP_CALC,D2_APP_CLOCK,D2_APP_EDIT,D2_APP_PAINT,D2_APP_IMAGE,
       D2_APP_SOUND,D2_APP_TERM,D2_APP_JOY,D2_APP_HELP,D2_APP_SETTINGS,D2_APP_ICONS };
typedef struct {
    char magic[4];
    unsigned char version,kind,icon,reserved;
    char title[56];
} d2_app;

typedef struct {
    unsigned char head[17+16];
    d2_app item;
} d2_app_header;

static inline int d2_app_decode(const d2_app_header *header,d2_app *info) {
    const unsigned char *head=header->head;
    d2_app item=header->item;
    int ok=!memcmp(head,"D2IR",4) &&
        head[4]>=2 && head[4]<=4 && (head[13]>=80 || head[14] || head[15] || head[16]) &&
        !memcmp(item.magic,"D2AP",4) &&
        item.version==1 && !item.reserved && item.kind<=D2_TOOL && item.icon<D2_APP_ICONS &&
        item.title[0] && memchr(item.title,0,sizeof(item.title));
    if (!ok) return 0;
    for (const char *s=item.title;*s;s++) if ((unsigned char)*s<32) return 0;
    *info=item;
    return 1;
}

static inline int d2_lua_path(const char *path) {
    const char *ext=strrchr(path,'.');
    return ext && !strcasecmp(ext,".lua");
}

static inline int d2_source_kind(FILE *f) {
    char line[20]={0};
    fread(line,1,sizeof(line)-1,f);
    char *marker=line;
    if (!memcmp(marker,"\xef\xbb\xbf",3)) marker+=3;
    if (strncmp(marker,"// ",3) && strncmp(marker,"-- ",3)) return D2_CONSOLE;
    marker+=3;
    for (char *p=marker;*p;p++) if (*p=='\r' || *p=='\n') { *p=0; break; }
    if (!strcmp(marker,"@window")) return D2_WINDOW;
    if (!strcmp(marker,"@fullscreen")) return D2_FULLSCREEN;
    return D2_CONSOLE;
}

static inline int d2_app_info(const char *path,d2_app *info) {
    FILE *f=fopen(path,"rb");
    if (!f) return 0;
    if (d2_lua_path(path)) {
        int kind=d2_source_kind(f);
        fclose(f);
        const char *name=strrchr(path,'/');
        name=name?name+1:path;
        *info=(d2_app){{'D','2','A','P'},1,kind,0,0,{0}};
        snprintf(info->title,sizeof(info->title),"%s",name);
        return 1;
    }
    d2_app_header header;
    int ok=fread(&header,1,sizeof(header),f)==sizeof(header);
    fclose(f);
    return ok && d2_app_decode(&header,info);
}
#endif

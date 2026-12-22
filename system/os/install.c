#include "system.h"
#include "package.h"
#include "version.h"
#include <sys/stat.h>
#ifndef D2_MEDIA_SETUP
#include "commands.h"

void shell_stream_output(const char *text,unsigned n) { fwrite(text,1,n,stdout); }

int shell_read(int event,const char *prefix,char *line) {
    (void)prefix;
    (void)line;
    if (event!=D2_ASK_KEY) return -1;
    return d2_request(D2_TTY,D2_MORE,0,0,NULL,0,0);
}
#endif

int main(void) {
    char args[LINE];
    d2_drive src,dst;
    int n=d2_arguments(args,sizeof(args));
#ifdef D2_MEDIA_SETUP
    if (n) { puts("SETUP   Установить программы с этой дискеты на диск C:"); return 1; }
#else
    if (n<=0 || !strcmp(args,"/?") || !strcmp(args,"--help")) {
        puts("install dev          Установить Peka Dev");
        puts("install ID           Установить программу из каталога");
        puts("install A:/name.pek  Открыть локальный пакет");
        puts("install https://...  Получить программу от автора");
        puts("install A:           Установить с дискеты");
        return n<=0;
    }
    if (strcasecmp(args,"A:")) {
        char line[LINE];
        if (snprintf(line,LINE,"--install %s",args)>=LINE) { puts(problem(FS_LONG)); return 1; }
        int result=shell_stream("C:/bin/update.d2",line);
        if (result<0) puts(problem(result));
        return result?1:0;
    }
    d2_dirent e;
    char package[LINE]={0};
    int cursor=0;
    while ((cursor=d2_next("A:/",cursor,&e))>0) {
        int len=strlen(e.name);
        if (e.type!=FS_FILE || len<=4 || strcasecmp(e.name+len-4,".pek")) continue;
        if (*package) { puts("Укажите пакет: install A:/name.pek"); return 1; }
        snprintf(package,sizeof(package),"--install A:/%s",e.name);
    }
    if (cursor<0) { puts(problem(cursor)); return 1; }
    if (*package) return shell_stream("C:/bin/update.d2",package)?1:0;
#endif
    int err=d2_disk_info(A,&src);
    if (!err) err=d2_disk_info(C,&dst);
    if (!err && (!src.mounted || !dst.mounted)) err=-61;
    if (!err && !dst.writable) err=FS_RO;
    const char *folder="/";
#ifdef D2_MEDIA_SETUP
    unsigned bytes;
    if (!err) err=install_files(&src,&dst,folder,&bytes);
    if (!err) {
        printf("Установка с дискеты A:   %u КиБ   Свободно на C: %u КиБ\n",(bytes+1023)/1024,dst.free_bytes/1024);
#ifdef D2_DEV_SETUP
        struct stat s;
        if (!stat("C:/src",&s)) { puts("Сохраните свою папку C:/src под другим именем"); return 1; }
        puts("Peka Dev   Исходники для PekOS " PEK_VERSION ", нужно 16 МиБ ОЗУ");
#else
        puts("Введите папку на C: или нажмите Enter для установки в C:/");
        int len=d2_request(D2_TTY,D2_PROMPT,0,0,args,1,LINE);
        if (len<0) return 0;
        if (len) {
            folder=args;
            if (args[1]==':' && (args[0]=='C' || args[0]=='c')) folder+=2;
        }
#endif
#ifndef D2_DEV_SETUP
        puts("Файлы по совпадающим путям будут заменены.");
#endif
        printf("Установить в C:%s ?   Y / Esc\n",folder);
        int c=d2_request(D2_TTY,D2_MORE,0,0,NULL,0,0);
        if (!d2_yes(c)) return 0;
    }
#endif
    if (!err) err=install_files(&src,&dst,folder,NULL);
    if (err) { puts(problem(err)); return 1; }
    puts("Установка завершена");
    return 0;
}

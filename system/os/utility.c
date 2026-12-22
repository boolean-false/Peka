/* Утилиты собираются отдельными образами, каждый содержит только нужный обработчик */
#include "system.h"
#include "commands.h"
#include <errno.h>

#define print printf

#if defined(TOOL_TIME)
static void clock_utc(void) {
    unsigned now=d2_epoch();
    if (now==~0u) { puts("Часы реального времени недоступны"); return; }
    unsigned days=now/86400,year=1970,month=1;
    for (;;) {
        int leap=(year%4==0 && (year%100 || year%400==0));
        if (days<365u+leap) {
            static const unsigned char lengths[]={31,28,31,30,31,30,31,31,30,31,30,31};
            while (month<=12) {
                unsigned n=lengths[month-1]+(month==2 && leap);
                if (days<n) break;
                days-=n;
                month++;
            }
            break;
        }
        days-=365+leap;
        year++;
    }
    print("%02u.%02u.%u   %02u:%02u:%02u UTC\n",days+1,month,year,now/3600%24,now/60%60,now%60);
}

#elif defined(TOOL_DEV)
static void devices(void) {
    static const char *names[]={"","CPU","RAM","VIDEO","AUDIO","HDD","FDD","CLOCK",
                                "KEYBOARD","SERIAL","ROM","MOUSE","NET","SHARED","USB"};
    d2_device dev;
    int shared=SHARED_S;
    for (int i=0;!d2_request(D2_ENUM,i,0,0,&dev,0,sizeof(dev));i++) {
        print("  %02d   %-12s",i,dev.kind<sizeof(names)/sizeof(*names)?names[dev.kind]:"?");
        d2_info info;
        switch (dev.kind) {
        case D2_DEV_CPU: case D2_DEV_VIDEO: case D2_DEV_AUDIO: case D2_DEV_NET:
            if (!d2_describe(dev.handle,&info)) print("%s",info.model);
            break;
        case D2_DEV_RAM: print("%u КиБ",dev.value/1024); break;
        case D2_DEV_HDD:
        case D2_DEV_FDD:
            if (dev.value) print("%c:  %u КиБ%s",dev.kind==D2_DEV_HDD?'C':'A',dev.value/2,
                                 dev.caps&D2_DISK_WRITABLE?"":"  RO");
            else print("Нет носителя");
            break;
        case D2_DEV_USB:
            print("%u   ",dev.value);
            if (!dev.caps) print("Свободен");
            else if (!d2_describe(dev.handle,&info)) print("%s v%u",info.model,dev.caps);
            break;
        case D2_DEV_SHARED:
            if (dev.value) print("%c:/  USB-%04u",d2_drive_letter(shared++),dev.value);
            else print("Свободен");
            break;
        case D2_DEV_CLOCK: print("%u Гц%s",dev.value,dev.caps&1?" + RTC":""); break;
        case D2_DEV_KEYBOARD: print("UTF-8"); break;
        default: break;
        }
        print("\n");
    }
}


#elif defined(TOOL_TREE)
static int tree(char *path,int depth) {
    if (depth>=48) return FS_LONG;
    unsigned n=strlen(path);
    d2_dirent e;
    int i=0;
    while ((i=d2_next(path,i,&e))>0) {
        for (int j=0;j<depth;j++) printf("  ");
        if (e.type!=FS_DIR) { puts(e.name); continue; }
        printf("%s/\n",e.name);
        if (n+strlen(e.name)+2>LINE) return FS_LONG;
        strcpy(path+n,"/");
        strcpy(path+n+1,e.name);
        int rc=tree(path,depth+1);
        path[n]=0;
        if (rc) return rc;
    }
    return i;
}
#elif defined(TOOL_MORE) || defined(TOOL_FIND)
static int show(char *file,const char *pattern) {
    FILE *f=fopen(file,"r");
    if (!f) return -errno;
    char line[512],cache[BUFSIZ];
    setbuf(f,cache);
    int row=0;
    while (fgets(line,sizeof(line),f)) {
        if (pattern && !strstr(line,pattern)) continue;
        fputs(line,stdout);
        if (!pattern && ++row==19) {
            puts("Пробел - дальше   Esc - выйти");
            int k=d2_request(D2_TTY,D2_MORE,0,0,NULL,0,0);
            if (k==27 || k==3) break;
            row=0;
        }
    }
    int err=ferror(f);
    fclose(f);
    return err?FS_IO:0;
}
#endif

int main(void) {
    char args[LINE];
    if (d2_arguments(args,sizeof(args))<0) return 1;
    int help=!strcmp(args,"/?") || !strcmp(args,"--help");
    int err=0;
#if defined(TOOL_MEM)
    if (help) puts("MEM   Объём свободной оперативной памяти");
    else printf("Свободно %u КиБ ОЗУ\n",d2_request(D2_MEMORY,0,0,0,NULL,0,0)/1024u);
#elif defined(TOOL_DEV)
    if (help) puts("DEV   Список устройств и подключённых дисков");
    else devices();
#elif defined(TOOL_PS)
    if (help) puts("PS   Процессы, выделенная память и состояние");
    else {
        puts(" PID    Имя                       ОЗУ       Состояние");
        for (int i=1;i<=D2_TASKS;i++) {
            d2_job j;
            if (d2_job_info(i,&j)) continue;
            printf(" %3u    %-20.20s %5u КиБ   %s\n",j.pid,j.name,j.ram/1024,
                   j.background?"Фон":j.waiting?"Ожидание":"Активно");
        }
    }
#elif defined(TOOL_KILL)
    if (help || !atoi(args)) puts("KILL номер   Остановить фоновую задачу из PS");
    else err=d2_request(D2_STOP,atoi(args),0,0,NULL,0,0);
#elif defined(TOOL_TIME)
    if (help) puts("TIME   Дата и время UTC");
    else clock_utc();
#elif defined(TOOL_TREE)
    if (help) puts("TREE [путь]   Дерево каталогов и файлов");
    else {
        char path[LINE],*rest=args;
        strcpy(path,*args?shell_token(&rest):".");
        err=*rest?FS_INVALID:tree(path,0);
    }
#elif defined(TOOL_MORE)
    if (help || !*args) puts("MORE файл   Постраничный просмотр текста");
    else {
        char *rest=args,*file=shell_token(&rest);
        err=*rest?FS_INVALID:show(file,NULL);
    }
#elif defined(TOOL_FIND)
    char *rest=args,*pattern=shell_token(&rest),*file=shell_token(&rest);
    if (help || !*file) puts("FIND \"текст\" файл   Строки с указанным текстом");
    else err=*rest?FS_INVALID:show(file,pattern);
#endif
    if (err<0) { puts(problem(err)); return 1; }
    return 0;
}

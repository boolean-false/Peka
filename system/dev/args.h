#ifndef D2_DEV_ARGS
#define D2_DEV_ARGS
#include <d2_os.h>
#include "object.h"

/* Те же кавычки и разделители каталогов для команд и файлов параметров */
static inline int arguments(char *p,char **argv,int capacity,int paths) {
    int argc=0;
    while (*p) {
        while (*p && (unsigned char)*p<=32) p++;
        if (!*p) break;
        if (argc==capacity) fail("Слишком много параметров");
        char *dst=p;
        argv[argc++]=dst;
        int quote=0;
        while (*p && (quote || (unsigned char)*p>32)) {
            if (*p=='"') quote=!quote;
            else *dst++=paths && *p=='\\'?'/':*p;
            p++;
        }
        if (quote) fail("Пропущена кавычка");
        if (*p) p++;
        *dst=0;
    }
    return argc;
}

static inline int command_line(char *line,char **args,int capacity) {
    if (d2_arguments(line,256)<0) fail("Слишком длинная команда");
    return arguments(line,args,capacity,1);
}
#endif

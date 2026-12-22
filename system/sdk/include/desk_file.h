#ifndef DESK_FILE_H
#define DESK_FILE_H
#include <desk.h>
#include <pek_file.h>

/* 1 - запись подготовлена, 0 - отмена, отрицательное значение - ошибка */
static inline int desk_save_target(char *target,const char *file,const char *suggest,int ask,
                                    unsigned *serial,const void *original,int length,void *buffer) {
    if (ask || !*file) {
        char name[256];
        if (desk_ask(DESK_SAVE,"Сохранить как",*file?file:suggest,name)!=1 || !*name) return 0;
        int rc=pek_path(target,name);
        if (rc<0) return rc;
    } else strcpy(target,file);
    unsigned current=0;
    int n=pek_read(target,&current,buffer);
    if (n<0 && n!=-2) return n;
    const char *confirm=NULL;
    if (!strcasecmp(target,file)) {
        if (*serial!=current) return -116;
        if (n!=length || n<0 || memcmp(original,buffer,length)) confirm="Файл изменился на диске. Заменить?";
    } else if (n>=0) confirm="Файл с таким именем уже есть. Заменить?";
    if (confirm && desk_ask(DESK_CONFIRM,confirm,"Заменить",NULL)!=1) return 0;
    *serial=current;
    return 1;
}
#endif

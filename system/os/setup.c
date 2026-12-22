/* Установщик работает до запуска рабочего стола и не требует HDD с рабочей ОС */
#include "../desk/ui.h"
#include "../desk/pointer.h"
#include "package.h"
#include "version.h"

int W=640,H=400,system_drive;
enum { X=103, Y=55, WIDTH=434, HEIGHT=291, BUTTONS=308, LIST=215 };
enum { CHOOSE, CONFIRM, COPY, COMPLETE, FAILED };

static d2_drive src,hdd;
static const char *installed;
static int mode,pressed;

static void draw(int step,int err) {
    char text[96];
    int clean=mode==D2_REBUILD,repair=mode==D2_REPAIR;
    clip(0,0,W,H);
    rect(0,0,W,H,TRAY);
    panel(X,Y,WIDTH,HEIGHT,CANVAS);
    heading(X,Y,WIDTH,step==CHOOSE?"Установка":clean?"Чистая установка":repair?"Восстановление":"Обновление");
    gull(127,97);
    logotype(245,103,3,INK);
    unsigned size=hdd.sectors/2048;
    snprintf(text,sizeof(text),"Диск C     HD%u     %u МиБ",size,size);
    label(245,139,text,INK,268,0);
    if (installed) snprintf(text,sizeof(text),"Установлена %s     На диске A " PEK_VERSION,installed);
    else strcpy(text,"Установочный диск " PEK_VERSION "     16 МиБ");
    label(245,161,text,SLATE,272,0);
    rect(124,204,392,1,EDGE);
    if (step==CHOOSE) {
        if (installed) {
            static const char *names[]={"Обновить PekOS","Восстановить системные файлы","Чистая установка"};
            for (int i=0;i<3;i++) {
                int y=LIST+27*i;
                if (mode==(i+1)%3+1) tile(120,y,400,26,TINT,3);
                label(133,y+5,names[i],INK,372,0);
            }
        } else {
            label(124,228,hdd.mounted?"Диск C содержит другой том.":"Установить PekOS на диск C?",INK,397,0);
            label(124,253,"При установке все данные на диске C будут удалены.",SLATE,397,0);
        }
        button(311,BUTTONS,90,"Отмена",0);
        button(409,BUTTONS,107,installed?"Далее":"Установить",1);
    } else if (step==CONFIRM) {
        label(125,228,clean?"Удалить всё с диска C и установить PekOS?":
              repair?"Проверить и восстановить файлы PekOS?":"Обновить PekOS с диска A?",clean?22:INK,392,0);
        label(125,253,clean?"Это действие нельзя отменить.":"Документы и настройки сохранятся.",SLATE,392,0);
        button(124,BUTTONS,194,clean?"Очистить диск   Y":repair?"Восстановить   Y":"Обновить   Y",0);
        button(409,BUTTONS,107,"Отмена",1);
    } else if (step==COPY) {
        label(125,230,repair?"Проверка системных файлов":"Копирование файлов",INK,392,0);
    } else {
        label(125,228,err?"Не удалось записать систему":clean?"Установка завершена":
              repair?"Система восстановлена":"Обновление завершено",err?22:INK,392,0);
        label(125,253,err?problem(err):"Извлеките диск A и перезапустите компьютер.",SLATE,392,0);
        button(360,BUTTONS,156,err?"Закрыть":"Перезагрузить",1);
    }
    flip();
}

static int choice(int step) {
    for (;;) {
        /* Во время копирования нажатие ждёт завершения записи */
        if (d2_request(D2_POWER,D2_POWER_BUTTON,0,0,NULL,0,0)==1) {
            int err=d2_request(D2_POWER,D2_POWER_OFF,0,0,NULL,0,0);
            if (err<0) {
                draw(FAILED,err);
                step=FAILED;
            }
        }
        d2_mouse_event e;
        while (d2_mouse(&e)>0) {
            int hit=!pressed && (e.buttons&1);
            pressed=e.buttons&1;
            if (!hit) continue;
            if (inside(e.x,e.y,X+WIDTH-22,Y+4,18,17)) return 0;
            if (step==CHOOSE) {
                if (inside(e.x,e.y,311,BUTTONS,90,21)) return 0;
                if (inside(e.x,e.y,409,BUTTONS,107,21)) return 1;
                if (installed && inside(e.x,e.y,120,LIST,400,81)) {
                    mode=((e.y-LIST)/27+1)%3+1;
                    draw(step,0);
                }
            } else if (step==CONFIRM) {
                if (inside(e.x,e.y,124,BUTTONS,194,21)) return 1;
                if (inside(e.x,e.y,409,BUTTONS,107,21)) return 0;
            } else if (inside(e.x,e.y,360,BUTTONS,156,21)) return step==COMPLETE;
        }
        int k=d2_getkey();
        if (k==27 || d2_command_key(k)=='n') return 0;
        if (step==CHOOSE) {
            if (k==13) return 1;
            if (installed) {
                if (d2_command_key(k)=='u') { mode=D2_UPGRADE; return 1; }
                if (k==D2_DOWN_ARROW || k==D2_UP_ARROW) {
                    mode=(mode+(k==D2_DOWN_ARROW?0:1))%3+1;
                    draw(step,0);
                }
            }
        } else if (step!=CONFIRM) {
            if (k==13) return step==COMPLETE;
        } else if (d2_yes(k)) return 1;
        if (k<=0) d2_sleep_ms(12);
    }
}

int main(void) {
    char args[LINE],version[24];
    if (d2_arguments(args,sizeof(args))>0) {
        puts("Установка или восстановление PekOS с диска A");
        return 0;
    }
    if (d2_disk_info(A,&src) || !src.boot || !src.mounted) {
        puts("Загрузитесь с установочного диска A");
        return 0;
    }
    if (d2_disk_info(C,&hdd) || !hdd.writable) {
        puts("Для установки нужен доступный для записи HDD");
        return 0;
    }
    installed=hdd.mounted?installed_version(version):NULL;
    mode=installed?D2_UPGRADE:D2_REBUILD;
    load_pointers(1);
    select_pointer(ARROW,100);
    d2_text_mode(1);
    draw(CHOOSE,0);
    if (!choice(CHOOSE)) return 0;
    draw(CONFIRM,0);
    if (!choice(CONFIRM)) return 0;
    draw(COPY,0);
    int err=install_system(&src,&hdd,mode);
    draw(err?FAILED:COMPLETE,err);
    if (choice(err?FAILED:COMPLETE) && !err) {
        err=d2_request(D2_POWER,D2_RESTART,0,0,NULL,0,0);
        if (err<0) {
            draw(FAILED,err);
            choice(FAILED);
        }
    }
    return !err;
}

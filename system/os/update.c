#include "system.h"
#include "package.h"
#include "update.h"
#include "netio.h"
#include <d2_app.h>

static int window,check_only;
static UpdateInfo info;

static int disk_update(void) {
    d2_drive src,dst;
    int err=d2_disk_info(A,&src);
    if (!err) err=d2_disk_info(C,&dst);
    if (err || !src.mounted || !dst.mounted) { puts(problem(err?err:FS_INVALID)); return 1; }
    char version[24];
    const char *installed=installed_version(version);
    if (!installed) { puts("На диске C нет PekOS"); return 1; }
    d2_app meta;
    if (!d2_app_info("A:/sys/init.d2",&meta)) { puts("На диске A нет установщика PekOS"); return 1; }
    printf("На диске C   PekOS %s     На диске A   %s\n",installed,meta.title);
    puts("Обновить PekOS с A: без форматирования C:?   Y / Esc");
    int c=d2_request(D2_TTY,D2_MORE,0,0,NULL,0,0);
    if (!d2_yes(c)) return 0;
    err=install_system(&src,&dst,D2_UPGRADE);
    if (err) { puts(problem(err)); return 1; }
    puts("Обновление завершено. Извлеките дискету и перезапустите ПК");
    return 0;
}

static int command(int wait) {
    int action=0;
    for (;;) {
        int n=d2_receive(0,&action,sizeof(action));
        if (n) return n==sizeof(action)?action:UP_CANCEL;
        if (!wait) return 0;
        d2_sleep_ms(30);
    }
}

int update_cancelled(void) {
    return window && command(0)==UP_CANCEL;
}

static int terminal(int stage) {
    switch (stage) {
    case UP_CHECK:
        if (info.app) printf("Проверка   %s\n",info.url);
        else puts("Проверка обновлений PekOS");
        break;
    case UP_ASK: puts("Разрешите подключение на мониторе или роутере"); break;
    case UP_AVAILABLE:
        printf("%s %s   %u КиБ\n",info.app?info.title:"Доступна PekOS",info.version,(info.size+1023)/1024);
        if (info.app) {
            if (info.local) printf("%s   Файлов %u   Без подписи\n",info.source,info.done);
            else {
                printf("%s   %s\n",info.author,info.url);
                if (!info.trust) printf("Сверьте ключ с автором   %s\n",info.fingerprint);
                if (info.notes[0]) puts(info.notes);
            }
            printf("C:/apps/%s\n",info.folder);
        }
        if (check_only) return UP_STOP;
        puts(info.local?"Установить на C:?   Y / Esc":"Загрузить и установить на C:?   Y / Esc");
        if (!d2_yes(d2_request(D2_TTY,D2_MORE,0,0,NULL,0,0))) return UP_STOP;
        break;
    case UP_DOWNLOAD: printf("Загрузка   %u%%\n",(unsigned)(100.0*info.done/info.size)); break;
    case UP_VERIFY: puts("Проверка образа"); break;
    case UP_INSTALL: puts("Установка"); break;
    case UP_FILE: if (info.done<=6) puts(info.file); break;
    case UP_TRUST:
        printf("%s   %s\n",info.author,info.url);
        if (info.local==2) puts("Убрать источник? Установленные программы останутся.   Y / Esc");
        else {
            printf("Программ %u   Отпечаток ключа\n%s\n",info.done,info.fingerprint);
            puts("Доверять этому ключу и добавить источник?   Y / Esc");
        }
        if (!d2_yes(d2_request(D2_TTY,D2_MORE,0,0,NULL,0,0))) return UP_STOP;
        break;
    case UP_SAVED:
        puts(info.local==2?"Источник удалён":"Источник добавлен");
        if (*info.reason) puts(info.reason);
        break;
    case UP_SOURCE:
        printf("%s   %s   %u\n",info.author,info.url,info.done);
        if (*info.reason) puts(info.reason);
        break;
    case UP_ITEM:
        printf("%s   %s   %s   %s\n",info.id,info.title,info.current,info.version);
        if (*info.reason) puts(info.reason);
        break;
    case UP_LIST:
        if (info.size) printf("Недоступно источников   %u   %s\n",info.size,info.reason);
        else printf("Программ   %u\n",info.done);
        break;
    case UP_DONE:
        if (info.app) printf("Установка завершена   %s %s\n",info.title,info.version);
        else printf("PekOS %s установлена. Перезагрузите ПК\n",info.version);
        break;
    case UP_CURRENT: printf("Установлена последняя версия %s %s\n",info.app?info.title:"PekOS",info.version); break;
    case UP_FAILED: puts(info.reason); break;
    }
    return 0;
}

int update_status(int stage,unsigned done) {
    info.stage=stage;
    info.done=done;
    if (!window) return terminal(stage);
    int rc;
    while ((rc=d2_post(0,&info,sizeof(info)))==FS_BUSY) {
        if (update_cancelled()) return UP_STOP;
        d2_sleep_ms(20);
    }
    if (rc) return UP_STOP;
    if (stage==UP_AVAILABLE || stage==UP_TRUST) return command(1)==UP_ACCEPT?0:UP_STOP;
    if (stage==UP_INSTALL) return command(1)==UP_ACK?0:UP_STOP;
    /* При выходе процесса ядро освобождает очередь. Ждём, пока окно прочитает итог */
    if (stage==UP_DONE || stage==UP_FAILED || stage==UP_CURRENT || stage==UP_LIST || stage==UP_SAVED) command(1);
    return 0;
}

const char *update_error(int rc) {
    switch (rc) {
    case UP_SIGNATURE: return "Подпись обновления не прошла проверку";
    case UP_DATA: return "Повреждён список обновлений";
    case UP_MACHINE: return "Сначала обновите Peka";
    case UP_IMAGE: return "Образ повреждён. Повторите загрузку";
    case UP_DISK: return "На диске C нет установленной PekOS";
    case UP_CRYPTO: return "На этом ПК недоступна проверка подписи";
    case UP_REBOOT: return "Сначала перезагрузите ПК";
    case UP_PUBLISHER: return "Адрес или ключ издателя не совпадает";
    case UP_MINIMUM: return "Нужна более новая версия PekOS";
    case UP_OLDER: return "На ПК уже есть более новая версия";
    case UP_PACKAGE: return "Проверьте пакет и его описание";
    case UP_CONFLICT: return "Папка занята другой программой";
    case UP_OFFLINE: return "Подключите источник программы";
    case UP_ID: return "Нет такой программы в каталоге";
    case UP_SOURCES: return "Достигнут лимит источников программ";
    case FS_EXISTS: return "Файл или источник уже существует";
    case FS_FULL: return "Недостаточно места на диске C";
    case -71: return "Загрузка прервалась. Попробуйте ещё раз";
    default: return net_error(rc);
    }
}

int main(void) {
    char args[LINE];
    int n=d2_arguments(args,sizeof(args));
    if (n==2 && !strcasecmp(args,"A:")) return disk_update();
    if (n<0) return 1;
    window=!strcmp(args,"--window");
    check_only=!strcmp(args,"--check");
    if (!strcmp(args,"/?") || !strcmp(args,"--help")) {
        puts("update          Найти обновление и предложить установку");
        puts("update --check  Только проверить версию");
        puts("update A:       Обновить систему с дискеты");
        puts("update --apps   Проверить программы");
        puts("update --all    Обновить программы");
        puts("update dev      Обновить Peka Dev");
        puts("update --catalog   Получить каталоги программ");
        puts("update --cache     Показать каталог без сети");
        puts("update --sources   Показать подключённые источники");
        puts("update --add URL   Подключить каталог или index.bin");
        puts("update --remove URL   Удалить источник");
        return 0;
    }
    int rc;
    if (!n || window || check_only) rc=update_online(&info,check_only);
    else {
        window=!strncmp(args,"--gui ",6);
        rc=app_command(&info,args+(window?6:0));
    }
    if (!rc || rc==UP_STOP) return 0;
    if (!info.reason[0]) snprintf(info.reason,sizeof(info.reason),"%s",update_error(rc));
    update_status(UP_FAILED,0);
    return 1;
}

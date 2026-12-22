#include "system.h"

const char *problem(int error) {
    switch (error) {
    case D2_FAULT_MEMORY: return "Программа вышла за границы памяти";
    case D2_FAULT_DIVISION: return "Деление на ноль в программе";
    case D2_FAULT_CONVERSION: return "Сбой программы при преобразовании числа";
    case D2_FAULT_STACK: return "Переполнен стек вызовов программы";
    case D2_FAULT_SIGNATURE: return "Неверный вызов функции в программе";
    case D2_FAULT_CONTEXT: return "Неверный контекст возврата программы";
    case D2_FAULT_TRAP: return "Программа остановлена командой trap";
    case D2_FAULT_OTHER: return "Программа остановлена из-за ошибки";
    case -4: return "Выполнение прервано";
    case FS_MISSING: return "Путь не найден";
    case FS_IO: return "Ошибка чтения или записи";
    case FS_RO: return "Доступ запрещён";
    case -30: return "Нужен системный диск с правом записи";
    case FS_WIFI_LIMIT: return "Сохранено 8 сетей. Удалите одну через net forget";
    case FS_BUSY: return "Файл или устройство занято";
    case FS_EXISTS: return "Имя уже занято";
    case FS_NOT_DIR: return "Требуется каталог";
    case FS_IS_DIR: return "Требуется файл";
    case FS_INVALID: return "Неверное имя или формат";
    case FS_FULL: return "Недостаточно места на диске";
    case FS_CATALOG: return "В каталоге диска нет свободных записей";
    case FS_WORLD_MEMORY:
    case FS_RAM: {
        const char *why=error==FS_RAM?"Недостаточно оперативной памяти":"Достигнут лимит ОЗУ мира";
#ifndef D2_KERNEL
        d2_launch_memory m={0};
        if (!d2_request(D2_MEMORY,0,0,D2_LAST_LAUNCH,&m,0,sizeof(m)) && m.required) {
            static char detail[192];
            snprintf(detail,sizeof(detail),"%s\nНужно %u КиБ, доступно %u КиБ",why,
                     (m.required+1023)/1024,m.available/1024);
            return detail;
        }
#endif
        return why;
    }
    case FS_WORLD_STORAGE: return "Достигнут лимит файлов носителей в мире";
    case FS_LONG: return "Слишком длинное имя";
    case FS_NOT_EMPTY: return "Каталог не пуст";
    case FS_CHANGED: return "Носитель извлечён или заменён";
    case -12: return "Не хватает ОЗУ, выделенной программе";
    case FS_KERNEL_MEMORY: return "Не хватает ОЗУ, выделенной ядру";
    case FS_ENV_FULL: return "Список переменных окружения заполнен";
    case FS_APP_LIMIT: return "Слишком много записей в каталоге программ";
    case -19: return "Нет устройства или носителя";
    case -8: return "Неверный формат программы D2IR";
    case -9: return "Нет открытого файла";
    case -24: return "Слишком много открытых файлов";
    case -40: return "Слишком много переходов или вложенных сценариев";
    case -38: return "Вызов не поддерживается";
    case -61: return "Нет тома D2FS";
    default: return "Ошибка операции";
    }
}

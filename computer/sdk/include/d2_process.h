#ifndef PEKA_PROCESS_H
#define PEKA_PROCESS_H

#include "d2.h"

enum {
    D2_CREATE=1, D2_RUN, D2_REPLY, D2_KILL, D2_AVAILABLE, D2_GRANT, D2_RESET_IO, D2_TASK_INFO, D2_VALIDATE,
    D2_IO_VIDEO=1, D2_IO_INPUT=2, D2_IO_SOUND=4, D2_IO_SERIAL=8, D2_IO_ALL=15,
    D2_QUANTUM=0, D2_EXIT, D2_FAULT, D2_REQUEST, D2_SLEEPING,
    D2_CALL_MAX=32768, D2_TASKS=16
};

/* D2_RUN возвращает причину D2_FAULT в поле value */
enum {
    D2_FAULT_OTHER=-200, D2_FAULT_MEMORY=-201, D2_FAULT_DIVISION=-202,
    D2_FAULT_CONVERSION=-203, D2_FAULT_STACK=-204, D2_FAULT_SIGNATURE=-205,
    D2_FAULT_CONTEXT=-206, D2_FAULT_TRAP=-207
};

typedef struct {
    unsigned size, version, op, id, address, bytes;
    int value;
    unsigned rights;
} d2_task;

typedef struct {
    unsigned version, op, fd, pos, flags, address, input, output;
} d2_call;

typedef struct {
    d2_call msg;
    unsigned char data[D2_CALL_MAX];
} d2_mailbox;

static inline int d2_control(d2_task *t) {
    t->size=sizeof(*t);
    t->version=2;
    return d2_sys(D2_TASK,(int)(__UINTPTR_TYPE__)t);
}

/* Размер ОЗУ для запуска или ошибка загрузчика. Свободный слот не нужен */
static inline int d2_validate(const void *image,unsigned bytes) {
    d2_task t={.op=D2_VALIDATE,.address=(unsigned)(__UINTPTR_TYPE__)image,.bytes=bytes};
    return d2_control(&t);
}

/* Для программ с прямой загрузкой D2_CALL недоступен */
static inline int d2_request(unsigned op, unsigned fd, unsigned pos, unsigned flags,
                             const void *buf, unsigned input, unsigned output) {
    d2_call c={1,op,fd,pos,flags,(unsigned)(__UINTPTR_TYPE__)buf,input,output};
    return d2_sys(D2_CALL,(int)(__UINTPTR_TYPE__)&c);
}

#endif
